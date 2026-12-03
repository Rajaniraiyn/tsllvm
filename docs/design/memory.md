# Static-first memory management

Design as of main at `c370589d` (2026-12-02). Nothing here is implemented. It refines the layered plan in [survey §14](../../research/05-survey.md#14-layered-memory-management-instead-of-a-traditional-gc) and the decisions in [verified/12 Part D](../../research/verified/12-memory-runtime-and-papers.md#part-d-concrete-design-decisions-for-tsllvm) (D2 header, D3 pipeline), and replaces the collector in [gc.md](../gc.md) only if the gates in [§8](#12-phases-gates-and-kill-criteria) pass. Survey §14–19 land with [#644](https://github.com/Rajaniraiyn/tsllvm/pull/644).

Everything is inferred. There is no new syntax, annotation or behavior, and a failed proof costs speed or memory, never correctness ([principles](../principles.md) 1, 5 and 6: a TypeScript hint may nominate a placement, but only a proof or a count licenses a free).

**Stance.** This is not a collector that runs less often. It is compile-time memory management with deterministic release points. Every object has a release point the compiler can name: a frame exit, a region exit, a proven last use, or the instruction where its count reaches zero. Nothing is discovered by searching the heap. The one exception is the residual cycle reclaimer of [§7](#7-the-residual-reclaimer), which exists because of the undecidability boundary in §1 and is linked only when a proof fails.

**Targets.**
- RSS that tracks live data and returns to the OS at release points, never growing to GBs of dead objects
- no leaks, of memory or native resources
- high allocation throughput and low CPU overhead, with no pauses beyond a bounded release cascade
- scaling to Workers and automatically parallel loops
- one general mechanism, with specialized hot paths chosen per site

[§13](#13-comparison-plan) says how each is measured against other runtimes.

Markers: **[V]** source fetched and checked on 2026-12-02; **[B]** bibliographic record checked, content recalled; **[R]** recalled, not re-verified; **[X]** extrapolation that no source states.

## 1. The claim, and what cannot be claimed

**Definitions.**
- A *traditional GC* finds live objects by tracing from roots. It needs a root set (stack scan or stack maps, root tables), safepoints and mark state.
- *Dynamic reclamation* is any decision to free that is made at run time. A reference count reaching zero is one.

**What is impossible.** "Object *o* is never used after point *p*" is a nontrivial semantic property, so it is undecidable (Rice's theorem). Reachability is the usual run-time approximation, and static placement approximates reachability at compile time. JS adds two things that force a run-time answer for some programs:
- arbitrary mutable cyclic graphs, where a member dies only when its whole strongly connected component is unreachable
- WeakRef and FinalizationRegistry, which make that moment observable

So no compiler can free every object of every JS program statically.

**What is claimed.**

| Claim | Obligation |
|---|---|
| C1. Every free is safe | A free happens only on a static proof that no reference survives, or on a count reaching zero under the count invariant ([§5](#6-soundness-of-each-layer)) |
| C2. No tracing collector in the default configuration | No stack scan, root table, mark bits or safepoint polls are emitted. Every release happens at a deterministic point. The only dynamic mechanisms are counts and, when linked, the cycle reclaimer |
| C3. The cycle reclaimer is linked only on demand | It is linked only if some reachable allocation site is classified *cycle-candidate*. A program whose sites are all proven acyclic contains zero collector code, checked by symbol in CI |
| C4. Garbage is bounded | Unreclaimed garbage at any time is bounded by the candidate threshold plus open-region bounds ([§5](#6-soundness-of-each-layer)), so a program that stays under Node's heap limit in Node stays under it here |

**Not claimed.** Callback-heavy programs often build real cycles (an object that subscribes to an emitter it owns). Those programs link the reclaimer. "No traditional GC" holds for them; "no collector code" does not. The census in Phase A measures how common each case is before anything is built on the assumption.

## 2. Architecture

```
oxc front end     binding facts, capture sets, using scopes, eval/new Function resolution
MLIR dyn          points-to → effects and escape → grades and uniqueness → shape → placement
                  → RC insertion (Perceus order) → reuse, DPS, region and drop synthesis
LLVM IR           allocation attributes, AllocOpt port, RC pair removal, facts check mode
runtime bitcode   allocator, counts, optional reclaimer, optional weak tables
```

**Inference** produces, per allocation site and per SSA value:

| Fact | Domain | Technique |
|---|---|---|
| Points-to | may-point-to sets over allocation sites | Steensgaard everywhere, Andersen on selected regions |
| Escape | none, frame, loop iteration, async frame, heap, host | value-facts "Escape, ownership and uniqueness" row, with partial escape per branch |
| Grade | 0 (never observed), 1 (one owning reference), ω (shared) | abstract reference counting over `dyn` SSA |
| Shape verdict | acyclic, owner-group, may-cyclic | site graph, then restricted shape analysis |
| Summary | per function: footprint, frame, retains, frees, fresh results | bi-abduction-style bottom-up summaries |

**Placement** picks one class per site. The first class whose proof holds wins:

| # | Class | Proof needed | Reclaimed by |
|---|---|---|---|
| 1 | SSA | grade 0, or identity and layout never observed | nothing to reclaim |
| 2 | Stack | escape ≤ frame, bounded size | frame exit |
| 3 | Region | escape ≤ an inferred region, bounded count per region instance | one O(1) region free |
| 4 | Immortal image | built at compile time ([survey §11](../../research/05-survey.md#11-compile-time-evaluation-no-new-syntax)), or module-lifetime and bounded by program text | never |
| 5 | Unique heap | grade 1 on every path | static free or reuse at last use |
| 6 | RC heap | shape verdict acyclic or owner-group | count reaching zero |
| 7 | Cycle-candidate heap | none (the default) | count reaching zero, or the reclaimer |

**Operations** inserted after placement: drop at last use, reuse of a dead cell, region free, generation checks on weak edges, and destination passing.

**Residual reclaimer:** [§6](#7-the-residual-reclaimer).

Class 7 is the top of the lattice. Every analysis may give up and answer ω, heap, may-cyclic. That answer is always sound, so analysis budgets cannot affect correctness.

### Shape verdict in two tiers

1. **Site graph** (cheap, whole program). Nodes are allocation sites. There is an edge *s → t* if some strong reference in an object from *s* may point to an object from *t*. Edges come from points-to over every edge kind the layout ABI declares: properties, elements, prototype, closure captures, Map and Set entries, promise reactions, bound targets, frame spills. An opaque layout has edges to everything. A site outside every cycle of this graph (including self-loops) is **acyclic**. This is Nim's `canFormAcycle` moved from types to sites ([verified/12 A3](../../research/verified/12-memory-runtime-and-papers.md#a3-nim-arc-orc-and-yrc)).
2. **Restricted shape analysis** (only for sites inside a site-graph cycle that are hot or large). Lists and trees always fail tier 1 (`Node → Node`). Tier 2 tries a fixed menu of invariants, checked by a three-valued abstract interpretation with separation-logic frames:
   - **Birth order.** Every store into the cycle's sites writes an older object into a fresh, unpublished one. Edges then point from younger to older, so the heap is a DAG. This covers persistent updates, bottom-up builders and `JSON.parse` results.
   - **Unique-owner tree.** Every object from these sites has at most one incoming owning reference, and stores move ownership. A reachable cycle would need in-degree 2 somewhere.
   - **Owner group.** A cycle whose closing edges are written once and never again (a parent pointer set in the constructor, a closure that captures the object holding it). The members share one count ([§5](#6-soundness-of-each-layer)).
   - Anything else is **may-cyclic**.

Full TVLA is exponential in the predicate set. The fixed menu keeps it bounded, in the way Infer fixes its list and tree predicates.

## 3. The techniques, evaluated for JS

| Technique | Verdict | How it is applied internally |
|---|---|---|
| Perceus dup/drop and drop-guided reuse ([paper](https://www.microsoft.com/en-us/research/publication/perceus-garbage-free-reference-counting-with-reuse/), [FP²](https://doi.org/10.1145/3607840) [B]) | Adopt as the core of classes 5–7 | D3.3 pipeline unchanged. Perceus needs explicit control flow; `dyn` completions already are ([unified-core §4](unified-core.md#4-completions-and-suspension-describe-control)), so drops go on throw edges. The garbage-free theorem does not carry over (cycles) |
| Lobster ownership inference ([doc](https://aardappel.github.io/lobster/memory_management.html) [V]) | Adopt | One owner per SSA value, borrows elsewhere, a dup only where a second owner is needed. Lobster reports about 95% of count operations removed, on a statically typed language that reports cycles at exit instead of collecting them. Expect less here; the gate measures it |
| Vale generational references ([post](https://verdagon.dev/blog/generational-references) [V]) | Adopt for weak edges only | A weak edge is (pointer, generation). A slot's generation changes on free. Used for WeakRef, weak key lists, IC holder and callee caches, the atom table and cross-isolate port links, so none of these is a root or needs a sweep. Not used for strong references: a failed check there would be a use-after-free report, not a JS behavior |
| Vale region borrowing ([post](https://verdagon.dev/blog/zero-cost-borrowing-regions-overview) [B]) | Adopt as an effect fact | If a function's summary says it frees nothing and stores nothing into pre-existing objects, every reference into the pre-existing heap is borrowed for the whole call. No counts and no generation checks inside |
| Safe C ownership checker ([repo](https://github.com/safe-c-project/safe-c), [checker](https://github.com/safe-c-project/safe-c/blob/main/clang/lib/CIR/FrontendAction/SafeCOwnership.cpp) [V], fetched 2026-12-03) | Adopt the checker shape as a fact source, not the language | A C ownership and borrow checker written as a dataflow over ClangIR, an MLIR dialect, chosen because it has one `store` where C has many. Each value is Own, Static, Borrow (with a parent) or Dead. An owner moves on use; a borrow lives only in locals and parameters; changing what an object owns kills every other borrow with the same root. Aliasing is allowed within a thread, which fits JS better than exclusive `&mut`. An operation with no rule is an error, which here means ω and heap placement. Library calls carry a contract table (what makes an owner, which calls may free it), the shape for runtime-call effects. Each rule has a small Lean model, and adversarial "hole" judges keep every escape as a test: the check-mode gate for class 5 (#717). The point is optimization, not a safety mode: a proved owner is a static free or in-place reuse, a proved borrow is `noalias`/`nonnull` with no count, a borrow-free owned graph moves to a worker with no locks or copies, and a proved bound deletes its check and its cold path |
| Region inference ([MLKit](https://elsman.com/mlkit/), [Carp](https://github.com/carp-lang/Carp/blob/master/docs/Memory.md), [C3](https://c3-lang.org/language-common/memory/) [B]) | Adopt, with a bound | Regions are call frames, loop iterations, async frames and Worker isolates. MLKit's known failure is a region that lives too long. A site joins a region only if its allocation count per region instance is statically bounded or its objects are live to region exit [X] |
| Mutable value semantics ([Hylo](https://doi.org/10.5381/jot.2022.21.2.a2) [B]) | Adopt where identity is unobserved | A copy (`{...o}`, `slice`, `structuredClone`, typed-array copy) of a unique dead source becomes an in-place update. Lazy copy-on-write only for large ArrayBuffer copies and string slices, which share counted backing storage |
| Usage grades 0/1/ω ([QTT](https://doi.org/10.1145/3209108.3209189) [B]) and uniqueness ([Clean](https://wiki.clean.cs.ru.nl/Clean) [R]) | Adopt as inferred facts | Grade 0 is erased, grade 1 is freed or updated in place, ω is counted. Survey §14 and §18 rejected these as *language features*. As inferred facts with an ω fallback they need no restriction |
| Bi-abduction ([Infer](https://fbinfer.com/docs/separation-logic-and-bi-abduction/), [JACM](https://doi.org/10.1145/2049697.2049700) [B]) | Adopt the summary structure, not the tool | Each function gets a footprint and a frame computed once, bottom-up over call-graph SCCs. `A * B` (disjoint heaps) licenses no-alias, borrows across calls and the tree invariant. Infer targets bug finding and is unsound by design in places; here an unproved entailment answers ω |
| Shape analysis ([TVLA](https://doi.org/10.1145/514188.514190) [B]) | Adopt, restricted | §2 tier 2 |
| Partial escape analysis ([Graal](https://doi.org/10.1145/2544137.2544157) [B]) | Adopt | A site is virtual on the paths where it does not escape and materialized on the cold edge that leaks it (a throw, an IC miss, a rare store). Roadmap 1.4 |
| Destination passing ([DPS](https://doi.org/10.1145/3122948.3122949), [Gibbon](https://github.com/iu-parfunc/gibbon) [B]) | Adopt for sequences and text | Spreads, `concat`, template literals, `join`, `JSON.stringify` and `map` write into a caller-sized destination. Gibbon's packed trees apply only to `JSON.parse` output that is consumed and dropped; deferred |
| MLton defunctionalization ([paper](https://doi.org/10.1145/1159876.1159877) [B]) | Adopt under closed-world proof | When points-to gives a call site a closed set of lambdas, the closure is a tag plus a fixed-size environment and the call is a switch. A function *object* is materialized only when its identity or properties are observed (principle 1) |
| One-Shot Bufferize ([docs](https://mlir.llvm.org/docs/Bufferization/) [V]) | Adopt the analysis, spike the pass | Its read-after-write conflict analysis on SSA use-def chains decides in-place versus copy for unique arrays and typed arrays. The pass itself skips ops that are not tensor-typed, so `dyn` needs its own interface. Spike: lower proven-unique numeric kernels to `tensor` and reuse the pass and its ownership-based deallocation |
| ASAP ([Proust](https://www.cl.cam.ac.uk/techreports/UCAM-CL-TR-908.html) [V]) | Adopt for class 5 only | A synthesized per-shape traversal frees a unique subtree at last use. ASAP's general scan-at-run-time fallback is not used; the fallback here is a count |
| Allocation attributes and AllocOpt ([survey §19](../../research/05-survey.md#19-giving-llvm-every-fact-we-have), roadmap 0.4) | Adopt | See §9 |
| GoFree, OCaml exclaves, Verona SCC counting, CTRC ([survey §18](../../research/05-survey.md#18-experimental-languages-memory-and-data-structures)) | As already surveyed | Compiler-inserted frees are class 5. Exclaves are caller-frame placement in class 2. SCC counting is the owner group and the frozen image |

## 4. JS obstacles

| Obstacle | Why it is hard | Answer that matches Node |
|---|---|---|
| Closures | A closure captures cells that outlive the frame. `this.h = () => this.x` and a recursive local closure are cycles | Bindings assigned once are captured by value. A closure passed to a callee whose summary says "not retained" stays on the stack or is inlined. Write-once self-cycles are owner groups. Everything else is counted, and may-cyclic if the site graph says so |
| Prototype chains | Every instance reaches its prototype through its shape. `C.prototype.constructor` is a cycle | Shapes and prototypes from static class and literal sites are immortal: their number is bounded by program text. Shapes created by dynamic keys are counted by their instances. Shape → prototype is an edge in the site graph. A class expression evaluated repeatedly is an owner group, or may-cyclic if `constructor` is rewritten |
| Cyclic graphs | Doubly linked lists, parent pointers, DeltaBlue's variable ↔ constraint edges | A region absorbs any graph that dies with it. Write-once back edges are owner groups. The rest are candidates for the reclaimer |
| Promises, async frames | A suspended frame is owned by a reaction on the awaited promise. The frame may hold that promise | A frame is grade 1: owned by one reaction, the ready queue or the running activation, and freed at completion (as today). There is a cycle only if the awaited promise is live across its own await; spill liveness decides. A pending promise that is dropped drops its reactions and their frames without resuming them, which is what Node does |
| Generators | The object holds its frame; the frame may hold the object | Non-escaping generators are already fused into loops. Otherwise as async frames. Dropping a suspended generator never runs `finally`, as in Node |
| `eval`, `new Function` | Code outside the closed world | Constant sources are compiled as ordinary code. Others are compile errors today ([roadmap Phase 2.0](roadmap.md#phase-2-real-projects)). If the runtime-source tier (Phase 4) is linked, every binding a direct `eval` can see and every object reachable from globals is ω and cycle-candidate, and runtime-compiled code follows the full count protocol with no elision. The count protocol is the ABI, so this stays sound |
| Proxy | Any operation may run a trap | An access on a value that may be a Proxy is an unknown call in the effect summary: it may retain its arguments and store anywhere reachable. Proofs about objects that flow there fall to ω |
| Getters, setters | A property read or write may run code | Same rule, unless a shape proof or guard excludes accessors. A setter may retain the value, so an unproved store is an escape |
| WeakMap, WeakRef, FinalizationRegistry | Reachability becomes observable | [§5](#5-weak-references-at-deterministic-release-points) |
| Module namespaces | Module environments and namespace objects | Modules are never unloaded, so module records and namespaces are immortal. Their slots hold counted references. A cycle through an immortal object is not garbage |
| Workers, SharedArrayBuffer | Threads | One heap per isolate, with no pointers between isolates (Pony ORCA's isolation, without its message protocol), so counts stay non-atomic. Automatically parallel loops ([survey §17](../../research/05-survey.md#17-trusting-typescript-hints-more-and-automatic-parallelism)) give each task a MaPLe-style leaf region; the loop is proven pure, so leaves cannot point at each other, and a join hands the leaf's pages to the parent. `postMessage` clones by destination passing into the receiver's heap. Transfer moves a unique backing store. A SharedArrayBuffer backing store is the only shared allocation: it has an atomic count, touched at creation and release only, and holds no pointers. Port links across isolates are generational, so no strong cross-isolate cycle exists. Terminating a Worker frees its pages and runs its resource release list |
| Heap out of memory | Node prints `FATAL ERROR: … JavaScript heap out of memory` and aborts [R] | Live bytes are counted against Node's limit (`--max-old-space-size`). At the limit, run the reclaimer over all candidates if it is linked, then print Node's message and abort. C4 is what makes this match Node for programs that fit in Node |

## 5. Weak references at deterministic release points

WeakRef and FinalizationRegistry are tied to release points, not to a collector.

**What the spec requires** ([ECMA-262, managing memory](https://tc39.es/ecma262/multipage/managing-memory.html) [B]):

| Rule | Text, paraphrased |
|---|---|
| W1. Liveness | A target may be cleared only if no execution that ignores WeakRefs could observe its identity. Any timing after that is allowed, including never |
| W2. Atomic clearing | When a set of objects is cleared, every WeakRef target, registry cell, WeakMap entry and WeakSet entry for the whole set is emptied together |
| W3. KeepDuringJob | `new WeakRef(t)` and a successful `deref()` add the target to the kept list. The host empties the list only when no JS is running (`ClearKeptObjects`). So within a job, `deref()` is stable |
| W4. Cleanup between jobs | Registry callbacks run as host-enqueued jobs, never inside other JS |

**How each release point satisfies them.**

| Release point | Mechanism |
|---|---|
| Count reaches zero (classes 6, 7) | The release path reads one side-metadata bit, "has weak cells". If set: bump the slot's generation, which empties every WeakRef to it at once; drop the key's inverted WeakMap table; move its registry cells to the dispatcher's cleanup queue. No JS runs during a release, so W2 holds. A cascade or a reclaimed cycle is cleared as one set before control returns to JS |
| Proven last use (class 5) | Allowed by W1: after the last strong use, nothing that ignores WeakRefs can observe the object. The same hook runs at the static free |
| Frame or region exit (classes 2, 3) | The region records its weak-targeted objects in a short list and runs the same hook for each before the reset. Objects with no weak cells cost nothing |
| Unproven cycle | The reclaimer releases the cycle, with the same hook |

**W3, exactly.** The kept list holds a counted reference for class 5–7 targets and a *pin* on the frame or region for class 2–3 targets.
- A count held by the kept list means the count cannot reach zero inside the job.
- A static free of an object that may have been passed to `new WeakRef` or returned by `deref` in the current job moves to the checkpoint: the kept list becomes the last owner.
- A pinned region defers its reset to the checkpoint. A pinned stack object is placed in a region instead.
- The dispatcher empties the kept list at the existing host checkpoint, after the microtask queue drains ([gc.md](../gc.md#weak-references)). Releases triggered there run their hooks and queue cleanup jobs.

So a target seen by `deref()` in a job is the same object for every later `deref()` in that job.

**W4, exactly.** A release never calls JS. It only appends cells to the cleanup queue, which already exists as a dispatcher admission class. The dispatcher admits cleanup at a later checkpoint, takes the cell off the registry before calling the callback, and honors `unregister` for cells still waiting. Unregister tokens are generational edges.

**WeakMap and WeakSet** use the inverted representation [X]: the value lives in a side table owned by the key, indexed by map. A dead key drops its values through ordinary counts. The map keeps a generational key list, so its own release removes its entries. Ephemerons become ordinary edges and need no fixed point. A value that references its key is a cycle through the key; the site graph sees it and the site becomes a cycle candidate.

**Also:**
- Non-registered symbols as weak targets use the same slot metadata.
- `gc()` under `--expose-gc` and `$262.gc` run the reclaimer if linked, and are otherwise no-ops.
- Release is usually earlier than in Node. Difftests accept every spec-allowed timing; tests that need a specific timing use controlled release points.

## 6. Soundness of each layer

**The count invariant (I).** For every counted object, the stored count is at least the number of owning references. Every other reference is a borrow whose owner is a live stack value or root that cannot be dropped or overwritten during the borrow. A borrow from a heap field ends at the first call or store that may write that field.

| Layer | Claim | Argument |
|---|---|---|
| SSA, stack | No reference outlives the frame | Escape analysis over-approximates every flow: return, capture, heap store, host, suspension, throw. An unmodeled flow is an escape |
| Region | No reference to a region object survives region exit, and held garbage is bounded | Same escape proof at region scope, plus the bound rule. A store that could publish a region object fails the proof at compile time; nothing escalates at run time |
| Immortal | Never freed | Trivially safe. Leak-free because the set is bounded by program text |
| Unique heap | The one owner's last use is the object's last use | Grade 1 means no second owning reference exists on any path. Borrows end before the free under (I) |
| Reuse | Overwriting a dead cell is invisible | The cell is unique and dead, so no reference can compare or read it. The shape word is rewritten (verified/12 B5) |
| RC heap | A count of zero implies unreachable | (I). Leak-free because a counted object that is unreachable and on no cycle has count zero |
| Owner group | Members die together | The closing edges are write-once, so every member reaches every other for the group's whole life. One count over external references is then exact [X: model-check with the D3.2 encoding] |
| Cycle candidates | The reclaimer frees exactly unreachable candidates | Bacon–Rajan trial deletion subtracts internal edges; what keeps a positive count is externally referenced. Under (I) every stack reference is counted or borrowed from a counted one, so no stack scan is needed (D3.6) |
| Weak edges | A stale weak edge is never followed, and W1–W4 hold | Generation mismatch, or the release hook ran first; [§5](#5-weak-references-at-deterministic-release-points) |

**Why compiled code cannot use-after-free:** every free is one of the rows above. There is no unproven free, which is the V `autofree` failure survey §18 rejects.

**Bounded garbage (C4):** candidates are buffered up to an adaptive threshold (D3.6), regions obey the bound rule, and a sticky count needs 2³¹ counted references to one object, which is 16 GiB of reference slots.

## 7. The residual reclaimer

- **Algorithm:** synchronous trial deletion as in D3.6: candidates buffered on decrement-to-nonzero, colour bits in side metadata, adaptive threshold, the `rcSum == edges` shortcut, the re-entrancy guard.
- **Scope:** only objects from cycle-candidate sites are buffered. A field move (`x = a.f; a.f = y` with nothing in between) is a transfer with no count change, so tree rotations do not flood the buffer.
- **Region-scoped trace** is the alternative for a region whose contents are known and whose roots are its few entry points. It is a later optimization, not a second mechanism.
- **Linking:** through `tsllvm_rt_link_features`, like every other strategy ([survey §12](../../research/05-survey.md#12-per-site-and-per-instance-strategies)). No candidate site means no reclaimer, no candidate buffer and no colour metadata.
- **Size:** survey §14 estimates 4–6 KB beyond the allocator.
- **The existing mark-sweep** stops being a product path. It stays behind `-C memory=trace` as the fallback until the gates pass, and afterwards as a test oracle ([§9](#11-verification)).

## 8. Native memory per target and per-site allocators

Placement classes map onto the page layer `tspal` of [survey §7](../../research/05-survey.md#7-memory) (roadmap 1.8). Each OS gets its native calls, not a common subset.

| Operation | Linux | macOS | Windows | Freestanding |
|---|---|---|---|---|
| Reserve the isolate cage | `mmap(PROT_NONE, MAP_NORESERVE)`, aligned | `mach_vm_map` | `VirtualAlloc2` placeholder | caller-supplied arena |
| Commit a chunk | first touch, or `MADV_POPULATE_WRITE` when the size is known | first touch | `MEM_COMMIT` over a split placeholder | bump |
| Release a large region | `MADV_DONTNEED`, so RSS drops at once | `MADV_FREE_REUSABLE`, the call that lowers `phys_footprint` | `MEM_DECOMMIT` | reset the bump pointer |
| Release under a warm-pool limit | `MADV_FREE` | keep mapped | `MEM_RESET` | — |
| Grow a large buffer | `mremap` | `mach_vm_remap` [R] | extend into the placeholder | copy |
| Huge pages | opt-in `MADV_HUGEPAGE` on long-lived dense spans, measured first | — | large pages, opt-in | — |

**Regions are OS reservations.**
- A region is a chain of chunks from the cage. A small region (most call frames and iterations) bumps inside one recycled chunk, and its free is a pointer reset.
- A region past a size threshold owns whole chunks. Its free is one decommit or reset call per chunk run, so RSS returns at the release point, not at some later collection.
- A small warm pool of chunks stays committed to avoid fault storms in tight loops. The pool has a byte cap, so idle RSS stays near live data ([roadmap 1.8 target](roadmap.md#phase-1-throughput-and-memory-the-measured-gaps): live bytes + 10%).
- Worker isolates and parallel leaf regions are sub-cages. Terminating a Worker releases its cage in one call.

**The heap image uses copy-on-write pages.** Deeply immutable build-time objects sit in `.rodata` and are shared between processes. The rest of the image is in `.data`, mapped copy-on-write. Image objects are immortal, so no count is ever written to them and their pages stay clean and shared until the program itself mutates one (the reason CPython adopted [PEP 683](https://peps.python.org/pep-0683/) [R]). First-touch ordering of the image (survey §18) keeps startup faults low.

**Per-site allocator selection** ([survey §12](../../research/05-survey.md#12-per-site-and-per-instance-strategies), roadmap M.1). Each site carries an MLIR attribute, and unused allocators are deleted at link time.

| Allocator | Used by | Fast path | Free |
|---|---|---|---|
| None | class 1 | — | — |
| Frame bump | class 2 | `alloca` | frame exit |
| Region bump | class 3 | pointer bump, no header metadata beyond the object | reset or decommit |
| Immortal | class 4 | laid out at build time, or bump in a never-freed span | never |
| Unique size-class | class 5 | size-class pop; no count, no side bits | direct push at the static release point, or reuse in place |
| Counted size-class | classes 6, 7 | size-class pop | push at count zero; class 7 also has colour bits |
| Large span | any heap class above 8 KB | direct span | decommit at release |

Proofs choose the class. The census and PGO only tune within it: region chunk size, size class, whether a counted site is pre-sized, and where huge pages pay. A tuning choice can never change behavior, so a wrong profile costs only speed.

### Compressed and relative references

An internal representation choice with no syntax or behavior change. Evaluated here; adopted only behind the gate at the end.

**Prior art.**

| System | What it does | Lesson |
|---|---|---|
| V8 pointer compression ([post](https://v8.dev/blog/pointer-compression) [V]) | 32-bit offsets in a 4 GB cage. Up to 43% less V8 heap. A 35% Octane gap at first, mostly recovered; about 4% left from losing 32-bit Smis and unboxed double fields | The saving is large when *every* tagged field shrinks. The CPU cost is real and needed years of tuning |
| Java compressed oops and class pointers [R] | 32-bit references scaled by the 8-byte alignment, for heaps to 32 GB; a 32-bit class word | Scaling extends the range for free. The D2 header's `u32 shape_id` is already a compressed class pointer |
| Jai `*~s32` [R]; Odin `#relative` | An offset from the pointer's own address. Odin removed `#relative` from the compiler on 2024-11-14 in favor of a library package ([e72736a5](https://github.com/odin-lang/Odin/commit/e72736a5) [V]; the reason was not found) | Self-relative data is position-independent and can be copied or mapped as bytes. As a user-facing type it did not hold its place; as a compiler-chosen layout it costs users nothing |
| OCaml layouts and unboxed types (Jane Street) [R] | Fields of different widths in one block, described by its layout | Mixed-width fields need a per-layout description. Shapes already carry per-field representations (D2.2) |
| Lisp and Smalltalk tagged pointers [R] | Low bits distinguish immediates | Reserved low offsets can encode null, undefined and hole |
| CHERI [R] | 128-bit capabilities with bounds; integers cannot become pointers | The opposite trade: wider and checked. NaN-boxing cannot hold a capability, so CHERI is not a target for now |

**Mapping.**
- **Boxed values stay 64-bit** (D1). A slot that may hold a number keeps the NaN-box. Compression applies only to a slot whose shape-described representation is "reference or a reserved immediate": the `heap-ptr` and `acyclic-ptr` fields of D2.2, and a new packed-reference elements kind for arrays of objects.
- **`ref32`**, cage-relative: a 31-bit offset scaled by 8 plus one bit that selects the base, the isolate cage or the image. That reaches 16 GB of each. Offsets below a small constant are null, undefined and hole.
- **`rel32`**, self-relative: used inside the `.rodata` heap image. The image then needs no load-time relocations under ASLR, so its pages are never written and stay shared between processes. Absolute pointers would be relocated at startup, which dirties every page that holds one. This is the case that pays most, and it fits the copy-on-write image above.
- **Region-relative** is `ref32` within a single-chunk region, where the base is the object's own address masked to the chunk.
- **Width is chosen per shape, not per object.** All sites whose objects may reach the same access sites (one Steensgaard class) get the same choice, so compression never makes an inline cache polymorphic. A build whose heap limit exceeds the cage's reach uses 64-bit fields throughout.
- **Runtime tables** (shape transitions, atom tables, Map and Set entry indices) use 32-bit ids or offsets regardless.

**Soundness.**
- A compressed slot can only be written with a reference into its cage or the image. That holds by construction: every object of an isolate is in its cage, and a region-relative store is licensed only by the region proof. Large ArrayBuffer bytes live outside the cage and are reached through 64-bit raw pointers, never `ref32`.
- **LLVM provenance** ([synthesis D6](../../research/00-synthesis.md)). Encode is `ptrtoint`, subtract, shift, truncate. Decode is extend, shift, add, `inttoptr`. Decode is never a `getelementptr` from the cage base: the allocator's results are `noalias`, so a pointer derived from the cage base must not be used to reach them. Encoding exposes the object's address, which is correct, because a reference stored in the heap has escaped. This is the same shape as today's NaN-box decode. The address space stays integral (D9). Alive2 and `-C llvm-facts=check` cover it, and decoded pointers carry `!nonnull` and `!align`.
- **Conservative stack scan.** LLVM may keep a loaded 32-bit offset in a register across a call and decode later, which a conservative scan cannot recognize. In the default mode this does not matter: there is no scan, and a borrow across a call that may overwrite the field takes a count, which needs the decoded pointer first. The `-C memory=trace` fallback builds with compression off. The oracle lane traces the heap precisely through layouts, which know each slot's width.

**Effect, and the gate.**
- V8's 43% does not transfer. Here only reference-typed slots shrink; NaN-boxed slots do not. A node with two child fields goes from 40 to 32 bytes; an array of objects halves.
- Decode costs one add, and self-relative decode uses an address already in a register. Denser objects use fewer cache lines.
- Rejected: halving every value to a 32-bit tagged word as V8 does. It gives up unboxed doubles (D1) and would be a second layout policy (survey §12 allows two or three).
- Gate: the census reports the share of live bytes in reference-only slots. Adopt `rel32` for the image with Phase B. Adopt `ref32` only if it cuts steady RSS by 10%* on the corpus for at most 2%* CPU.

## 9. Where each analysis runs

| Stage | Analyses | Vendored or written |
|---|---|---|
| oxc front end (Rust) | Binding facts, capture sets, `using` scopes, constant `eval` resolution | Written; extends value-facts |
| MLIR `dyn` (C++) | Points-to, effects, summaries, grades, shape, placement, RC pipeline, reuse, DPS | Written. Needs roadmap 0.7 interfaces first |
| LLVM IR | `allockind`/`allocsize`/`alloc-family` on opaque allocate and free calls; AllocOpt port; pairing of `dup`/`drop` after inlining; facts check mode | AllocOpt ported from Julia (MIT). Pair removal written, after LLVM's ObjC ARC optimizer [R]. Attributor heap-to-stack is not in the default pipeline [R]; evaluate it |
| Runtime bitcode (C) | Allocator, counts, reclaimer, weak tables | Written |

**SVF: not vendored into the compiler.** Checked on 2026-12-02:
- [SVF](https://github.com/SVF-tools/SVF) is AGPL-3.0-or-later (`LICENSE.TXT`). tsllvm is MIT. Linking it would change the compiler's license.
- Its `build.sh` pins LLVM 22.1.0. tsllvm is on LLVM 23, so every bump would need patches.
- After DynToLLVM, JS values are NaN-boxed `i64` and properties are shape-indexed slots. SVF's field sensitivity follows LLVM types and GEPs, so most JS edges would collapse into one unknown object [X].
- Placement must be known before lowering, so an analysis on lowered IR arrives too late.

Decision: implement Steensgaard and Andersen on `dyn`, where sites, shapes and edge kinds are explicit. Use SVF's design as the reference (its `WPA` directory has `Steensgaard.h`, `Andersen.h` and flow-sensitive solvers; CFL and SABER are separate modules [V]). Optionally run SABER, SVF's leak and double-free detector, as an out-of-process CI check over the runtime's C bitcode. That needs no vendoring and links nothing. Revisit if SVF's license or the lowered representation changes.

**Compile time.** The front end already takes minutes on 0.5 MB inputs ([roadmap Phase 2.0](roadmap.md#phase-2-real-projects)), so every analysis has a budget:
- Steensgaard runs on the whole program. It is near-linear ([paper](https://doi.org/10.1145/237721.237727) [B]).
- Summaries are computed once per function, bottom-up over call-graph SCCs, and cached by function hash.
- Andersen and tier-2 shape analysis run only on site-graph cycles and ω sites that are hot (PGO, or static loop depth) or large in the census.
- Each function has a node and iteration budget. On exhaustion the answer is ω, heap, may-cyclic.
- Decisions are deterministic, and `-v` prints each site's class and the proof or the reason it failed.

## 10. Worked examples

| Pattern | Sites and inference | Placement and operations |
|---|---|---|
| `bench/class-layout.js`: `new Record(i)` in a loop, two fields read | `Record` never escapes the iteration; grade 0 after field forwarding | SSA. 200,800 allocations become 0 |
| Splay (Octane) | Payload trees are built bottom-up and never mutated: birth order, acyclic. `Node` has `left`/`right` and no parent pointer [R]; rotations are field moves; insert stores old subtrees into a fresh node | Payloads: RC heap, freed in a stackless cascade when their node dies. `Node`: unique-owner tree if tier 2 proves it, else candidate. With field moves a candidate `Node` is rarely buffered. No reclaimer if the proof holds |
| DeltaBlue (Octane) | `Variable.constraints` ↔ constraint → variable edges are mutable in both directions [R]; a whole plan is dropped per iteration | Cycle-candidate heap. The reclaimer is linked. Plans, strength constants and iterators are stack or SSA |
| Redux-style reducer: `{...state, todos: state.todos.map(f)}` | Old state is unique if no listener keeps it. `map` gets an inlined closure. Unchanged elements keep identity | Unique: spread and `map` reuse in place, writing only changed fields. If the caller compares `prev !== next`, reuse fires only on paths where the comparison folds. Shared: fresh allocation, old state counted; birth order makes it acyclic |
| String building: `s += x`, templates | Strings have no cycles. The accumulator is unique | Append in place with geometric capacity; templates size once and write once |
| JSON round trip | `JSON.parse` has a built-in summary: fresh, unique root, tree. `JSON.stringify` only reads | Handler-local parse results go in the frame's region. Otherwise unique heap with a synthesized free. Stringify writes into the destination buffer, or the socket buffer when the string only flows to a write |
| Callback closures: `xs.map(x => x * k)`; `em.on("data", c => this.buf.push(c))` | First: callee does not retain; closed lambda set. Second: the closure escapes into the emitter; a cycle exists if `this` reaches `em` | First: no allocation. Second: RC heap, and candidate when the site graph has the cycle. `removeListener` or close breaks it early |
| Async request handler | The frame is grade 1. Temporaries die before completion. The result promise is private if the caller ignores it | Frame on the unique heap, freed at completion. Temporaries in a region attached to the frame, freed with it. The promise is elided when its identity is private and rejection is routed directly ([execution-substrate §1](execution-substrate.md#when-a-job-can-disappear)) |

## 11. Verification

**Native resources.** Per [roadmap rule 5](roadmap.md#rules-that-apply-to-every-item):
- Every native resource has a resource layout with a release hook and a Node-defined lifetime ([survey §7](../../research/05-survey.md#7-memory)).
- `using` and `DisposableStack` give the compiler a visible end of lifetime: dispose runs at scope exit as the spec requires, and the storage is then freed or reused if unique.
- A resource that is not disposed is released when its count reaches zero. That is earlier than a tracing GC would do it, and within what Node allows.
- Resource layouts are never placed in a region, so a region reset never has to run a release hook that can fail or block.
- Isolate teardown walks the resource list.

**Tooling.**

| Tool | What it checks |
|---|---|
| `-C mem-facts=check`, beside `-C llvm-facts=check` (roadmap F.1) | Every static fact becomes a trap. All objects carry shadow counts. A static free asserts count 1; region exit asserts no outside reference; a borrow asserts its owner is live; a grade-0 value traps if materialized; freeing an acyclic-class object asserts it is on no cycle |
| Trace oracle | In a CI lane the existing mark-sweep marks from its roots at every turn. No freed object may be marked. Every unmarked object must be freed, buffered or in an open region |
| ASan/LSan lane | Objects are individual `malloc` blocks, so ASan sees static frees and LSan sees leaks after teardown |
| [Alive2](https://github.com/AliveToolkit/alive2) | Translation validation of the pair-removal pass and of IR that carries allocation attributes |
| Heap census | Per site: bytes, deaths within a turn, bytes on cycles, peak count. It is the gate input and the regression signal |
| Difftest with reclaim stress | `TSLLVM_GC_STRESS=1` runs the reclaimer at every candidate registration. Run with each class forced off, and with deliberately wrong placements under check mode (principle 5) |
| RSS bound, fd count | 1× against 10× iterations (roadmap 1.9) |
| Model check | The RC encoding and owner-group delegation, before shipping (D3.2) |
| Symbol check | An acyclic corpus program contains no reclaimer or tracer symbols |

## 12. Phases, gates and kill criteria

Baselines are from [survey §1](../../research/05-survey.md#1-measured-state-of-the-release-binary) and [gc.md](../gc.md). Thresholds marked * are proposals to confirm in Phase A. Roadmap 1.1 (general safepoints for the tracer) proceeds in parallel: it is the fallback if a kill criterion fires.

| Phase | Build | Gate |
|---|---|---|
| A. Measure and classify | Heap census. Steensgaard, site graph and the classifier, reporting only; no change to generated code | No site the classifier calls acyclic, unique or non-escaping is contradicted by the census on the corpus. The survey §14 gate: most allocated bytes sit in classes 1–6 |
| B. L0 placement | SSA, stack, region and image placement; precomputed shapes; allocation attributes and the AllocOpt port; DPS for strings and spreads | class-layout 200,800 → 0 allocations and ≤ 10 ms. The 1 GB probe (3M objects) at a few MB with no collection. string-concat allocations down by 10×* |
| C. Unique heap | Grades, static frees, reuse, field moves, summaries, check mode, trace oracle | Check-mode and oracle lanes clean on the corpus. bench/json and generator-resumed exit bytes within 2× of live* |
| D. Counts | RC heap behind `-C memory=static`; pair removal; owner groups; inverted WeakMap | Splay ≤ 142 MB (Node), DeltaBlue ≤ 143 MB. No benchmark more than 5% slower than `-C memory=trace`*. The symbol check passes |
| E. Reclaimer | Trial deletion, linked on demand; heap-limit behavior | DeltaBlue at 70–90 MB (survey prediction). RSS bound holds on a cyclic corpus. The four weak test262 directories do not regress |
| F. Default | `static` becomes the default. Tier-2 shape analysis and Andersen on hot regions. Workers | Splay within 100–150 MB with the reclaimer unlinked or idle. Memory analyses under 20% of compile time on the two large front-end probes* |

**Kill criteria.**
- **K1.** In Phase A, under half of allocated bytes fall in classes 1–6. Then stop after Phase B and C, and keep the tracer with roadmap 1.1, as survey §14 says.
- **K2.** In Phase D, counted mode is more than 10% slower* than traced mode in geomean on Richards, DeltaBlue and Splay after pair removal. Then keep the tracer as the core and keep classes 1–5.
- **K3.** A static free is found unsound and check mode did not catch it. That analysis is off by default until check mode can.
- **K4.** The compile-time gate fails after budgets are tightened. Tier 2 becomes opt-in.

### Phase A census

`mise run bench:heap-census` compares the normal executable with one built
with `TSLLVM_HEAP_CENSUS=1`. The latter records requested bytes, the most
recent traced live bytes, peak outstanding allocation count, and observed
deaths before or after a host checkpoint. These are collector observations.
An allocation can become unreachable before the sweep that records its death.
Native bytes charged to the collector are included in the gate denominator.

The first reporting-only classifier proves a lower bound on classes 1–6.
It follows the receiver aliases of ordinary own data definitions from a
literal. An unused literal is an SSA candidate and a literal confined to
those definitions is a unique heap candidate. An unmodelled use or join
falls to class 7. The known string layout can only retain its immutable
backing and is acyclic. Runtime-only allocations retain their C source
locations. The census records observed strong edges between
sites and reports live bytes at sites in a cycle of that graph. A site
cycle is a conservative estimate because it can join edges from different
allocation instances or different snapshots. The gate uses these
conservative facts.

The [CI bench run](https://github.com/Rajaniraiyn/tsllvm/actions/runs/47124520342/job/144323457448)
measured the NaN-box build at `-O2`. Both builds matched Node on all four
workloads. Times are medians of three fresh processes per build.

| Workload | Managed allocations | Allocated bytes | Classes 1–6 bytes | Live bytes | Live bytes at cyclic sites | Swept before next checkpoint | Baseline ms | Census ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Splay | 1,328,698 | 203,922,716 | 58,698,060 | 329,434 | 135,456 | 0 | 335.80 | 381.48 |
| Richards | 7,820 | 587,048 | 304,264 | 339,776 | 141,296 | 0 | 11.11 | 11.92 |
| DeltaBlue | 26,303 | 1,600,066 | 882,778 | 360,512 | 150,208 | 0 | 15.84 | 16.84 |
| Escaping control | 10,913 | 1,135,216 | 267,240 | 769,398 | 632,456 | 0 | 5.54 | 7.04 |

The census took 1.14×, 1.07×, and 1.06× the baseline time on Splay, Richards,
and DeltaBlue, respectively, and 1.27× on the escaping control. The cycle
column counts sampled live bytes at sites in an observed cycle of the site
graph. The same-checkpoint sweep count was zero in each run.

Classes 1–6 account for **29.05%** of allocated bytes across the three Octane
workloads combined. The escaping control is excluded from the gate. Apply K1
with the current classifier. Keep tracing as the fallback and stop after
Phases B and C. Defer counted ownership and cycle-only reclamation until a
census can prove coverage for at least half of allocated bytes.

## 13. Comparison plan

No number below exists yet. This is the plan for getting them.

**Workloads.**
- The repo's bench and corpus sets, which run unchanged on Node/V8 and Bun/JSC.
- A fixed cross-language subset with idiomatic, reviewed ports to Go, Java, Swift and Rust: binary-trees, Richards, DeltaBlue, Splay, a JSON round trip, a reducer loop, string building, and an HTTP-style request loop. The Rust and Swift ports come in two variants where the data is a graph: arena or index-based, and `Rc<RefCell>` / class references with `weak`.

**Metrics and how they are taken.**

| Metric | Method | Target for tsllvm |
|---|---|---|
| Peak RSS | the fork + `wait4` harness of survey §1 | below Node and Bun on every workload |
| Steady RSS | RSS sampled after 1× and 10× iterations, and RSS ÷ live bytes | flat between 1× and 10×; ratio ≤ 1.1 plus a constant |
| Allocation throughput | allocations per second on allocation-bound workloads; allocations avoided, from the census | fewer allocations than any comparator on the same source; throughput within reach of a bump allocator on what remains |
| p99 latency, longest pause | per-request latency in the request loop; longest release cascade or reclaimer run | no pause outside the lazy-decrement budget (D3.5) |
| CPU | user + sys time; share spent in counts, release and the reclaimer, from the 1 kHz sampler | memory management under 5% of CPU* on object-heavy workloads |
| Binary size | bytes of memory-management code linked | 0 for programs that never allocate; no reclaimer for acyclic ones |

**Comparators and what each one tests.**

| Runtime | Why it is in the set |
|---|---|
| Node (V8), Bun (JSC) | Same source. Generational and concurrent tracing; the oracle for behavior |
| Go | A concurrent tracing GC with escape analysis and value types |
| Java (G1, ZGC) | The throughput ceiling for tracing collectors; partial escape analysis in Graal |
| Swift | ARC without whole-program reuse or regions; manual `weak` |
| Rust | Static ownership with annotations; the floor for memory overhead |

Results go in [measurements.md](../../research/measurements.md) with the method, like every other measurement.

## 14. Against Rust, honestly

Rust is the reference for deterministic memory. The comparison is an expectation to be tested by §13, not a result.

**Where this design can match it, with no annotations:**
- SSA and stack placement give what Rust values give.
- A class 5 object is a `Box` whose drop the compiler placed. It is dropped at last use; Rust drops at scope end.
- Borrows are inferred from effect summaries instead of written as lifetimes.
- Regions give arena allocation without an arena crate or lifetime plumbing.

**Where it can do better:**
- **Fewer allocations.** Reuse, destination passing and regions are chosen across the whole program. Idiomatic Rust calls the global allocator per `Box` and per collection, and frees a tree by walking it; a region frees in O(1).
- **Graphs.** Safe Rust expresses shared mutable graphs with `Rc<RefCell<T>>`: two counts per allocation, a borrow flag checked on each access, manual `Weak` back edges, and a leak if a cycle is missed. Here a write-once back edge is an owner group with one count and no per-access check, a region absorbs a cyclic graph whole, and the remaining cycles are reclaimed.
- **No atomic counts.** Isolation is proven per Worker, so counts are plain increments. Rust needs `Arc` for anything that may cross threads.
- **Build-time heap.** Module initialization runs at compile time into a shared image. Rust's `const` evaluation cannot build heap graphs.

**Where Rust stays stronger:**
- **Guarantees.** In Rust a failed ownership proof is a compile error, so the cost model is fixed by the source. Here a failed proof silently becomes a count or a cycle candidate. A small edit can move a site to a slower class. `-v` and a CI budget on class counts make that visible, but do not prevent it.
- **No residual mechanism.** Rust never links a reclaimer and has no count that the programmer did not write.
- **Layout.** Rust has no object header, inline value types and monomorphized generics. A JS object here keeps an 8-byte header and a shape.
- **Separate compilation.** Rust's guarantees are modular. These proofs need the closed world and analysis budgets.
- **Thread safety** is proven by types across shared memory; here it comes from not sharing.

## 15. Prior art and what is new

| System | Infers | User must write | Cycles | Fallback |
|---|---|---|---|---|
| Koka, Lean 4 | dup/drop, reuse, borrows (Lean) | Nothing, in a functional language | Not collected | None |
| Lobster | Ownership, about 95% of counts removed | Static types | Reported at exit | Counts |
| Nim ORC | Cursors, sink | `{.acyclic.}`, `sink` hints | Trial deletion by type | — |
| Swift | ARC pairs | `weak`, `unowned` | Leak | — |
| Vale | Region borrows | Regions, `pure` | Not applicable (single owner) | Generation check faults |
| MLKit | Regions | Nothing, in ML | Dies with region | Optional GC |
| Hylo, Clean, Austral | — | Uniqueness or ownership types | Excluded by types | — |
| ASAP | Free points and scanning code | Nothing | Handled by scans | Run-time scans |
| GoFree | Explicit frees | Nothing | Go GC | Go GC |
| GraalVM Native Image | Partial escape, image heap | Nothing | Tracing GC | Tracing GC |
| Infer | Footprints, leaks | Nothing | — | Reports only |
| V8, JSC | Escape analysis in the JIT | Nothing | Tracing GC | Tracing GC |
| **tsllvm (this design)** | Grades, uniqueness, shape, regions, separation summaries | Nothing | Regions, owner groups, then trial deletion linked on demand | Counts; the old tracer as an oracle |

**What is new here, and what is not.** "New" means this survey found no system that combines the parts this way [X]; each part has prior art, named in the right column.

| # | Combination | Prior art for the parts |
|---|---|---|
| N1 | Inferred 0/1/ω grades, restricted shape analysis and separation summaries over an unannotated dynamic language, where every failed proof becomes a count instead of an error, and the results are also handed to LLVM as allocation attributes | QTT, Clean, TVLA, Infer, Perceus, LLVM `allockind` |
| N2 | Cycle handling decided per allocation site, down to linking no reclaimer at all | Nim `canFormAcycle` (per type, always linked) |
| N3 | Weak references cleared at deterministic release points, with KeepDuringJob as a count or a region pin, and ephemerons reduced to counted edges by the inverted WeakMap | Vale generations; Swift side tables [R] |
| N4 | Turn, request and async-frame regions that are OS reservations, so a region exit is a decommit and a deterministic weak release | MLKit regions; Verona per-region strategies |
| N5 | A build-time heap image on copy-on-write immortal pages that no count ever dirties | GraalVM image heap; PEP 683 |
| N6 | Per-site allocators chosen by proof and tuned by census and PGO, with unused allocators removed at link time | Zig explicit allocators; MLGO |
| N7 | Owner groups: one count for a statically known write-once cycle | Verona SCC counting for frozen graphs |
| N8 | The old tracing collector kept only as a CI oracle for every static free | — |
| N9 | Reference width inferred per shape, with a self-relative read-only image that needs no relocation | V8 and Java compress globally; Jai and Odin expose it as a type |

The risk is in the combination and in JS's cycle rate, which is why Phase A measures before anything is built.
