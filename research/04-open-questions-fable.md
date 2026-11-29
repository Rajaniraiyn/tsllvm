# Open questions: independent recommendations (Fable)

Written from prior knowledge only, with no web research and without reading the other research notes. Citations are from memory; check years before quoting them.

## 1. Closed-world vs open-world

**Recommendation.** Make closed-world the default release target, but build it as a thin whole-program layer over separately compiled, cached modules that always carry a complete generic (open-world) version. Closed-world then only adds specialisations and removes guards; it is never required for correctness.

**Design.**
- **Per-module artefact**, content-addressed by (source hash, compiler version, flags), containing:
  - native code for the *generic ABI* (boxed values, dynamic dispatch, all guards present);
  - serialised high-level MLIR (JS dialect, before lowering);
  - a *summary*.
- **Summary contents**: exports, call edges, shapes created, per-function effect/escape/ownership signatures (borrowed vs owned parameters, returns-fresh, may-capture), and "world effects" (mutates a builtin prototype, uses `with`/`eval`, computed property writes on escaping objects, `Object.setPrototypeOf`).
- **Thin whole-program phase** in the style of ThinLTO (Johnson, Amini, Li, CGO 2017): read summaries only, solve call graph, shape flow and ownership to a fixpoint, then emit per-module *specialisation requests* (clone `f` for these argument shapes, borrow parameter 2, devirtualise this call site, import this callee's MLIR for inlining). Backends then run in parallel per module.
- **Incrementality** through a query graph with early cutoff: a body edit that leaves the summary unchanged recompiles one module. Package artefacts for node_modules are cached globally per package version.
- **World assumptions as first-class objects**, for example "`Array.prototype` iteration is unmodified" or "class `C` has no subclasses":
  - closed-world proves them and deletes the check;
  - open-world compiles the same code with a one-load *validity cell* check (like V8 protector cells) whose failure branch calls the generic version;
  - in JIT mode, loading code flips cells and ORC re-specialises from the embedded MLIR.
- **Build modes**: `dev` links generic artefacts only, with no whole-program phase, for near-instant rebuilds; `release` runs the thin phase; `release --open` keeps the validity cells for plugin hosts.
- **Pre-initialisation**: evaluate the deterministic prefix of module top-level code at build time and serialise the resulting heap into `.data`, following GraalVM Native Image ("Initialize Once, Start Fast", Wimmer et al., OOPSLA 2019) and Wizer. The build-time evaluator is the compiler's own output running in a sandboxed process. Anything touching I/O, time, randomness or the environment stops the snapshot at that point; the rest runs at startup in the original order.

**Why this beats the alternatives.** Pure open-world leaves every prototype lookup and call guarded and every allocation escaping. Monolithic closed-world (classic LTO, or MLton-style whole-program compilation) gives compile times that kill developer experience and has no answer for plugins. Summaries plus a generic baseline give closed-world precision at roughly ThinLTO cost.

**Risks.**
- *Imprecise analysis on real node_modules* (computed keys, mixins, monkey-patching). Imprecision must degrade to the generic path, never to a build error. Track "percentage of call sites devirtualised" per package as a product metric.
- *Summary fixpoints defeating incrementality.* Keep summaries context-insensitive and monotone; get context sensitivity from cloning requests.
- *Snapshot divergence.* Use a strict effect allow-list and an opt-out flag.

**Milestone 1.** Per-module artefact with generic ABI, the summary format, and a cache. One whole-program client only: call-graph-driven devirtualisation with validity cells. Measure rebuild time after a one-line edit in a 2,000-module app.

## 2. Trusting TypeScript types

**Recommendation.** Never trust a TS type and never throw on a type mismatch. Use types as *predictions that choose which specialisation to build*, and make *shapes* the proof: one shape check establishes a whole object's layout and field representations, and whole-program analysis then deletes most of those checks.

**Design.**
- **Three fact levels in the IR**:
  - `proven`: derived by our own inference from actual source, including the JS in node_modules. `.d.ts` files are hints only, except for our own runtime, where we make them truthful.
  - `guarded`: a TS annotation or profile, with a check.
  - `unknown`.
- **Shapes carry representations.** A TS `class` or interface literal yields a pre-planned shape with fixed slot offsets and per-field representation (`f64`, `i32`, `ref<Shape>`, `any`), as in V8 field-representation tracking and Self maps (Chambers and Ungar, 1989).
  - Generic stores (from `any` code, casts, reflection) go through the shape's store path. A store that violates a field representation *migrates the object to a generalised shape*.
  - Typed code holding a stale shape assumption fails its next shape check and takes the generic path. No object is ever in a state its shape does not describe, so a check implies the invariant *deeply for that object and shallowly for its references*. This is the transient cost model (Vitousek, Swords, Siek, POPL 2017) without wrappers or blame.
- **Where checks go.** At the entry of a specialised function clone, at loads from `any`-typed locations, and after calls to unproven callees. They do not go at every use.
- **Function-level versioning instead of deoptimisation.** Each function has a generic body plus typed clones. Guards are hoisted to clone entry or to loop preheaders, before side effects, so failure is a plain call to the generic body. For guards that cannot be hoisted, the generic body is split at the guard point into a continuation function that the typed clone tail-calls with live values boxed. This is basic block versioning (Chevalier-Boisvert and Feeley, ECOOP 2015) done ahead of time; there is no interpreter and there are no frame-reconstruction tables.
- **Elimination.** The closed-world shape-flow analysis proves that values reaching a parameter only come from typed allocation sites, which removes the entry guard and often the generic clone's call edge. Dominating checks and validity cells cover the rest. Numeric representation (`number` as int32 vs double) comes from range analysis and overflow checks, not from TS.
- **On failure**: slower code with identical semantics. A build-time *trust report* lists every annotation that is unprovable or contradicted, and a `--types=trap` dev mode turns guard failures into diagnostics.
- **Opt-in `sound` regions** (per file or package) may reject `any`/casts at compile time so guards are provably absent. Unlike Static Hermes (Mikov, 2023), which as I recall throws on a failed boundary cast, a boundary failure here still falls back to the generic path. Related prior art: Safe TypeScript (Rastogi et al., POPL 2015) and StrongScript (Richards et al., ECOOP 2015).

**Why this beats the alternatives.** Always-guarded hints pay everywhere. Throwing sound modes change JS semantics and split the ecosystem. Deep (Typed Racket-style) checks have pathological boundary costs ("Is Sound Gradual Typing Dead?", Takikawa et al., POPL 2016). Ignoring TS throws away the best free predictor of intended shapes and monomorphism.

**Risks.**
- *Code-size growth from clones.* Clone only on summary or profile evidence, share generic continuations, and outline cold paths.
- *Shape-migration storms.* Cap generalisations per shape and report them.
- *Structural typing gives one interface many layouts.* Specialise per allocation-site shape with small polymorphic dispatch, not per TS type.

**Milestone 1.** Shapes with field representations and migration; typed and generic clone pair with entry guards for classes and numeric locals; the trust report. Validate with test262 running with typed clones forced on.

## 3. Cycle collection / GC backstop

**Recommendation.** Build a custom, non-moving, per-isolate RC heap with precise (Perceus) counts and a Bacon–Rajan-style trial-deletion collector, then add an adaptive backup mark that runs at event-loop turn boundaries. Do not adopt LXR/MMTk as the core.

**Design.**
- **Heap.** mimalloc-style size-segregated pages with thread-local free lists (Leijen, Zorn, de Moura, 2019). Header is a 32-bit shape id plus a 32-bit RC with colour and buffered bits.
- **Isolates.** JS isolates are single-threaded and `worker_threads` do not share objects, so RC is *non-atomic*. Only `SharedArrayBuffer` backing stores and cross-isolate handles use atomic counts. If later languages need shared objects (Ruby, free-threaded Python), add biased RC (Choi, Shull, Torrellas, PACT 2018).
- **Counts stay exact.** Perceus (Reinking, Xie, de Moura, Leijen, PLDI 2021) with borrow inference (Ullrich and de Moura, "Counting Immutable Beans", 2019) and reuse analysis. Every borrow is covered by a live counted owner, so RC is always at least the number of heap-internal references. That is the only invariant trial deletion needs. It therefore needs *no stack scanning, no statepoints, no stack maps*, and stock LLVM works.
- **Cycle candidates.** A decrement to non-zero buffers the object (Bacon and Rajan, ECOOP 2001). Shapes proven acyclic at compile time (strings, boxed numbers, typed arrays, shapes whose fields are all acyclic) are "green" and never buffered. Closed-world analysis makes most allocation sites green.
- **Turn-boundary trick.** When the microtask queue drains, the native stack is empty and roots are exactly globals plus pending handles and callbacks. A precise mark needs no stack maps there. The runtime chooses per cycle between trial deletion (cost proportional to the candidate subgraph) and a root mark (cost proportional to the live heap). Marking can move to a helper thread using a snapshot-at-the-beginning (SATB) barrier that is nearly free, because an RC store already loads the overwritten value to decrement it. The same empty-stack points allow optional page evacuation later, with identity hashes kept in the header.
- **Long synchronous turns** fall back to trial deletion at allocation-triggered points; it is correct with a live stack.
- **Weak semantics.**
  - `WeakRef.deref()` pushes a counted reference onto a per-job keep-alive list, cleared at job end (the spec's KeepDuringJob).
  - Weak cells are cleared on free via a header bit and a side table.
  - `FinalizationRegistry` callbacks are queued as tasks.
  - `WeakMap` entries are ephemerons: trial deletion counts a value edge as internal only when its key is in the trial set.
- **Regions and stack allocation.** Non-escaping objects get no header RC traffic and are invisible to the collector. A region-to-heap store promotes by copy at the escape point.

**Why this beats the alternatives.** LXR (Zhao, Blackburn, McKinley, PLDI 2022) and RC Immix (Shahriyar et al., OOPSLA 2013) use deferred, coalesced counts. Counts are then inexact between pauses, which invalidates Perceus uniqueness tests, in-place reuse and deterministic release. They also need stack roots, which means statepoints or conservative scanning. They optimise a problem (high RC traffic on multithreaded heaps) that compile-time elision and single-threaded isolates largely remove. A pure tracing GC contradicts the goals. MMTk remains a useful benchmark harness, not a dependency.

**Risks.**
- *Trial-deletion pathologies* on large live graphs that are repeatedly buffered (seen in Nim ORC). Mitigate with the adaptive mark, green typing, and candidate ageing.
- *Fragmentation* from non-moving pages. Mitigate with size classes and later turn-boundary evacuation.
- *RC cost on generic paths.* Keep borrow signatures in summaries so library code stays elided.
- *Stack-deep drop chains.* Use an explicit work-list for deallocation.

**Milestone 1.** Allocator, exact non-atomic RC, synchronous trial deletion with green shapes, and WeakRef/FinalizationRegistry/WeakMap passing test262. Instrument RC operations per allocation and cycle-collector time on a real Node workload.

## How the three interact

- Summaries (Q1) carry the ownership, escape and acyclicity facts that RC elision and green typing (Q3) depend on, and the shape-flow facts that delete type guards (Q2).
- Shapes (Q2) are the collector's type descriptors and its acyclicity source (Q3). Shape migration and validity cells (Q1) are one mechanism: an assumption fails and control moves to compiled generic code.
- The generic artefact is the single safety net for all three: open-world loading, wrong types and unanalysed ownership all degrade to the same correct, compiled slow path. The JIT re-specialises the same MLIR with profile-derived guarded facts.
- Build-time snapshots (Q1) produce an immortal, RC-free, pre-shaped heap segment, which reduces both startup time and collector work.
