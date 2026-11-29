# 12: Memory management, runtime representation, and the papers behind them (source-verified)

Date: 2026-11-29. Scope: what tsllvm should take from existing RC, cycle-collection, GC-rooting and JIT/AOT implementations and from ten papers, for its value encoding, object model and memory manager.

**Method.** The source of truth is code, commit history, PR/issue text, PEPs and mailing-list/discourse threads. Each repository was cloned blobless (sparse where large) into a scratch directory and read with `git log/show/grep` and `gh`. Nothing was built or executed. Papers were downloaded as PDFs, converted with `pdftotext -layout` and read in full. Where only a preprint was available, this says which version. Bibliographic data was checked against the PDF and the Crossref API. dblp could not be used because it served a bot check.

Clone HEADs:

| Repo | HEAD | Date |
|---|---|---|
| koka-lang/koka (`dev`) | d2ed42a9 | 2026-11-28 |
| leanprover/lean4 | 80362eee | 2026-11-28 |
| nim-lang/Nim (`devel`) | 142437fc | 2026-11-29 |
| JuliaLang/julia | 6a174c08 | 2026-11-28 |
| python/cpython | 0423fc6ca4 | 2026-11-29 |
| ruby/ruby (zjit/) | 955bf008d2 | 2026-11-29 |
| mmtk/mmtk-core | e9761ac90 | 2026-11-27 |
| matz/spinel | c24a05653 | 2026-11-30 |
| luajit-remake/luajit-remake | a1275ae | 2025-02-17 (last commit) |

Spinel is at github.com/matz/spinel. LuaJIT Remake lives at github.com/luajit-remake/luajit-remake; the Deegen paper links to that repository.

Labels: **[code]** read in source; **[PR]/[issue]** read on GitHub; **[paper §/Fig]** from the full text. **[extrapolation]** marks tsllvm-specific inference that no source states.

---

## Part A: Implementations

### A1. Koka: Perceus, reuse and kklib

**Compiler pipeline** [code `src/Backend/C/FromCore.hs:90-99`]: `boxCore` → `borrowedExtendICore` → `parcCore` (Parc.hs, "precise automatic reference counting (now called Perceus)") → `parcReuseCore` (ParcReuse.hs) → `parcReuseSpecialize` (ParcReuseSpec.hs).

- **RC insertion (Parc.hs).** Keeps a borrowed environment plus an owned multiset, as in the paper. Liveness is computed by walking the expression tree in reverse (`reverseMapM`).
- **Drop specialization** (`optimizeGuard` l.319 → `specializeDrop` l.356). After a match, `drop x` becomes `if is-unique(x) {drop unused children; free x} else {dup used children; decref x}`. This was simplified in bd39b4e2 (2025-02-10).
- **Reuse specialization** (ParcReuseSpec.hs). On the reuse path, only the changed fields are stored.
- **Borrowing is user-annotated, not inferred** [code]. `ParamInfo = Borrow | Own` (`src/Common/Syntax.hs:512`) comes from `^` parameters (`Syntax/Parse.hs:1238`). The hidden flag `--binference` (Options.hs:509) is threaded into `cFromCore`/`genModule` (FromCore.hs:75,77,90), but those are its only occurrences: **it is never read**.
- **Borrow bugs show up as space leaks, not crashes.** Examples: 9fad02c8 (2022-01, "Fix borrowing spaceleak"), b1ac9e2d/40f09878 (2023-02, borrowed boxed matches), 16744d93, 530d8325, b7637b37 (2026-08).
- **`fip`/`fbip` checking** lives in `src/Core/CheckFBIP.hs`. 5ed08b80 (2026-11-20) moved the layout queries that CheckFBIP and Parc share into one place, so the checker and the inserter cannot disagree.

**kklib header and RC encoding** [code `kklib/include/kklib.h:136-141`, `kklib/src/refcount.c:100-145`]:

- **Header (8 bytes):** `{u8 scan_fsize; u8 _field_idx; u16 tag; _Atomic int32 refcount}`.
- **Unique is 0.** The stored value N means N+1 references.
- **Thread-shared counts are negative and grow downward.** dup is an atomic decrement, drop an atomic increment.
- **Sticky bands sit below INT32_MIN+0x20000000.** There are two: "sticky-drop" and "sticky".
- **`INT32_MIN` = stuck** (overflowed, never freed). Statics are born stuck.
- **Why the sticky band is a range:** counts are first read non-atomically, so a stale read can lag by about 0.5e9.
- **Memory ordering:** increments relaxed, decrements release, the final decrement acquire.
- **Fast paths** (kklib.h:752-812): `dup` is `rc<0 ? cold : rc+1`; `drop` is `rc<=0 ? cold : rc-1`. **One signed compare covers unique, shared, sticky and stuck.**
- **Stack-less free** (`kk_block_drop_free_recx`, refcount.c:370+). It uses pointer reversal through the `_field_idx` header byte (3da56047, 2021-10-21) and has fast cases for `scan_fsize` 1 and 2, so deep lists never overflow the C stack.

**Decisions and reversals:**

- **8c54b7a1 (2021-10-13)** used a separate 8-bit `thread_shared` field. **2bed9ad2 (2021-10-18)** replaced it with sign encoding and the sticky range.
- **7045f95b (2026-07-15)** "fix cross-thread heap corruption from shared globals with plain refcounts". `kk_block_make_shared` negated with `-rc` where the encodings needed `~rc`. That off-by-one freed shared graphs early, and it was in the code from 2021 to 2026. The same commit fixed a heap-allocated, non-sticky evidence-vector singleton and racy lazy initialization of string literals.
- **046254c1 (2026-09-28)**: a value stored into a thread-shared ref must be marked shared before it is published. The 8-task test went from crashing 40/40 runs to passing 40/40.

**Copy:**
- The 8-byte header with a one-compare drop fast path.
- Immortal statics from birth.
- Stack-less freeing.
- The pass order box → RC → reuse → reuse specialization, and drop specialization on match.

**Avoid:**
- Depending on borrow annotations; TS has none.
- Hand-maintained RC encodings with no model; Koka's sat wrong for five years.

### A2. Lean 4: RC, borrow inference, reset/reuse

**Structural change in 2026** [PR, code]: `src/Lean/Compiler/IR/{RC,ExplicitRC,Borrow,ResetReuse,ExpandResetReuse}.lean` no longer exist. They were ported to the LCNF impure phase:
- ResetReuse: #12315 (2026-02-05)
- InferBorrow: #12413
- RC insertion: #12548
- ExpandResetReuse: #12665 (2026-02-26), which "prevents exponential code generation unlike the old one … ~15% decrease in binary size and slight speedups"
- EmitC: #12781

The new compiler became the default in #8577 (2025-06-20).

**Pass order** [code `src/Lean/Compiler/LCNF/Passes.lean:144-159`]: `pushProj, insertResetReuse, elimDeadVars, simpCase, inferBorrow, explicitBoxing, explicitRc, expandResetReuse, coalesceRC, pushProj, …`. Reuse insertion comes before borrow inference because reset targets must stay owned. Expansion and coalescing come after RC.

**Mechanisms** [code]:

- **InferBorrow.lean** starts with every parameter borrowed and demotes parameters to owned when:
  - they are passed to owned parameters of tail calls (a `dec` after a tail call is impossible);
  - they are reset/reuse targets;
  - owned-ness propagates to them from callees.

  Later refinements:
  - #13001: user `@[borrowed]` wins over reuse.
  - #13064: indexing a borrowed Array yields a borrowed value.
  - #13116: reads of persistent values count as borrows.
  - #13152: tagged scalars count as borrowed.
- **ExplicitRC.lean** inserts `dec` at first death and `inc` for owned uses that stay live. It also has **derived borrows**: a projection of a borrowed value is borrowed. #15251 and #15256 (2026-09) made this scope-sensitive.
- **ExpandResetReuse.lean** builds hot and cold join points on `isShared`. The hot path drops the `inc`s on projections and turns `dec token` into `del`.
- **CoalesceRC** (#13136) sums all `inc x` in a block into the first one and moves all `dec x` to the last one.
- **Shape-specialized `dec`** (#13788).

**Runtime** [code `src/include/lean/lean.h:179-184`]:
- The header is `{int m_rc; u16 m_cs_sz; u8 m_other; u8 m_tag}`. `m_rc > 0` means single-threaded, `< 0` multi-threaded (atomic), and `== 0` persistent/no RC. **Unique is 1** (`lean_is_exclusive`).
- `lean_dec_ref` is `rc>1 ? rc-1 : rc!=0 ? cold : nop`.
- The deletion todo-list is stored inside `m_rc`/`m_cs_sz`. This makes Lean incompatible with MTE/HWASAN (#13113, #13791).

**Overflow became a security issue in 2026** [PR]:
- **#14838 (2026-08-20)**: a 32-bit RC overflow was a use-after-free that "could be extended into a proof of False". The fix adopts Koka-style sticky counts, at +0.8%/0.6% instructions.
- **#14910**: a Lean model of the RC state machine.
- **#15241 and #15288**: deletion cascades were freeing sticky objects, and `lean_mark_mt` mishandled overflowed counts.
- The proofs are in `tests/verif/Verif/runtime/RC.lean`.
- **#15052 `markLinear`**: a debug bit that aborts on any non-linear write. It checks dynamically that an expected in-place update really happened in place.

**Copy:**
- Inferred borrows with the demotion rules above.
- The pass order.
- Join-point reuse expansion that does not duplicate code.
- Per-block inc/dec coalescing.
- Shape-specialized dec.
- Sticky saturation with a formal model.
- A `markLinear`-style assertion to test that `arr.push` and string `+=` reuse fires.

**Caution [extrapolation]:** Lean's derived borrows are sound because Lean data is immutable. In JS, a callee or a store can overwrite `a.f` and drop the value that was borrowed from it. tsllvm may derive a borrow from a projection only when no store or call that can alias `a.f` lies between the projection and the last use.

### A3. Nim: ARC, ORC and YRC

**ARC** [code `lib/system/arc.nim:35-49`]: the header is `rc: int`, with `rcIncrement = 8` or `16` so the low bits hold flags and colour. Under ORC it adds `rootIdx: int` (16 bytes total), which allows O(1) removal from the candidate buffer.

**ORC** [code `lib/system/orc.nim`]:

- **Algorithm.** Bacon–Rajan synchronous trial deletion (`collectCyclesBacon` l.384, "a pretty direct translation of … Fig. 2"). Colours live in the low RC bits.
- **Candidates are registered on decrement-to-nonzero** (`rememberCycle`/`registerCycle`, l.575-626), and only for types that can form a cycle. `canFormAcycle` (`compiler/types.nim:458`) decides this, or the `{.acyclic.}` pragma.
- **The per-object `maybeCycle` optimization is disabled**: `optimizedOrc = false` with the comment "XXX Still incorrect, see tests/arc/tdestroy_in_loopcond" (l.43-44).
- **Adaptive threshold** (l.464-510). The base is 128. If a collection freed at least half of what it touched, the threshold shrinks to `max(t*2/3, 16)`; otherwise it grows 1.5×.
- **Shortcut.** If `rcSum == edges`, everything traced is garbage and the scan phase is skipped.
- **Re-entrancy (#22927).** Destructors running during free can append to `roots`, so the threshold is set to `high(int)` while freeing.
- **Reverts.** #21799 and #21802 were reverted in #21804 (4a94f3606, 2023-05-07: "don't pass the tests").
- **Generational ORC (#26305, 2026-10-01).** Epochs of 64 collections. Cells that survive 3 trial deletions are treated as live external references within the epoch. Garbage reachable through promoted cells floats until the next epoch.
- **Async.** Nim's docs say async leaks under ARC because closures and futures form cycles. JS closures and promises are the same case.

**YRC** [PR #25495, merged 2026-02-09; `lib/system/yrc.nim`, 2088 lines]:

- **What it is.** A thread-safe cycle collector. The PR's benchmark: torcbench 0.163 s versus ORC's 0.107 s ("1.6x slower. But it's threadsafe and provably correct").
- **Lock-free stores.** A store does an atomic inc of the new value and an exchange of the slot. The dec of the old value is deferred to striped queues, which also acts as a SATB barrier.
- **Collection** has three steps:
  1. Capture the candidate subgraph into side arrays with one Tarjan SCC pass. The heap is not written.
  2. Compute deadness per SCC (`external = Σrc − internal − edges from dead SCCs`).
  3. Validate, then commit.
- **Proofs.** The collector has Lean and TLA+ proofs (`yrc_proof.lean`, `yrc_proof.tla`).
- **Bugs found after merge.** #26530 (2026-10-25): a TLA+ model found **four** lost-evidence bugs: a leak, an ABA use-after-free, a skipped-root leak, and a crossPend use-after-free. They were found eight months after merge. The proofs covered the algorithm, not the implementation.

**Cursor inference** [code `compiler/varpartitions.nim`]: a Steensgaard-style union-find analysis. A local is a non-counted cursor when its source graph is not mutated while the cursor is live. `compiler/injectdestructors.nim` inserts `=destroy`, `=sink` and `=wasMoved` from last-use analysis.

**Copy:**
- Candidate buffering on dec-to-nonzero, filtered by a static "can be cyclic" property.
- O(1) unregistration.
- The adaptive threshold, the `rcSum==edges` shortcut and the re-entrancy guard.
- Generational epochs.
- The YRC capture → SCC → validate → commit structure, which never mutates the heap during analysis and so can run incrementally.

**Avoid:**
- Dynamic per-object "maybe cyclic" bits.
- Assuming type-level acyclicity in JS. tsllvm must compute it per hidden class (see Part D).

### A4. Julia: late GC lowering in LLVM

**Representation** [code `src/llvm-codegen-shared.h:17-24`; doc `doc/src/devdocs/llvm.md`]:
- **Address spaces:** Tracked=10, Derived=11, CalleeRooted=12, Loaded=13.
- **Allowed casts:** only 0→{10,11,12}, 10→11 and 10→12.
- **No GEP in addrspace 10.**
- **Non-integral pointers.** There is no `inttoptr`/`ptrtoint` in these address spaces, and LLVM's non-integral pointer property enforces this. Metadata cannot, because LLVM drops it.
- **Explicit liveness.** `"jl_roots"` operand bundles and `gc_preserve_begin/end` keep values alive when no use is visible.

**LateLowerGCFrame** [code `src/llvm-late-gc-lowering.cpp`; algorithm in `src/llvm-gc-interface-passes.h`]:
- **Placement.** The pass runs late, after LLVM has removed dead error paths. It does:
  1. local scan;
  2. liveness and rootedness dataflow;
  3. live sets at each safepoint and an interference graph;
  4. **greedy colouring in a perfect elimination order** (SSA interference graphs are chordal);
  5. GC-frame placement, with slot stores sunk to the first safepoint that needs them.
- **No statepoints.** Julia does not use LLVM statepoints or stack maps; roots go in an explicit shadow-stack frame.
- **Safepoints.** A safepoint is a **volatile load from a per-thread page** that the GC protects (`lowerSafepoint`, `src/llvm-final-gc-lowering.cpp:117-125`).

**Write barriers and recent PRs:**
- `lowerWriteBarrier` (`src/llvm-final-gc-lowering-stock.cpp:57-110`) checks whether the parent is old-marked and whether any child is young, then calls `jl_gc_queue_root` with branch weights 1:9.
- **#63878 (2026-10-21)** elides barriers on fresh objects when no safepoint intervenes. It records that LLVM had **unsoundly removed mandatory barriers by forwarding the tag store across a safepoint**: #59547, a v1.12 regression, fixed by #59559 by making the tag load volatile.
- **#64913**: one-compare barrier using a permanent-object bit.
- **#63672**: late-lowered `julia.gc_alloc_memory`, so allocation optimizations can stack-allocate or SROA.
- **#64681**: quadratic dead-slot resets coalesced into a memset.
- **#62737**: field-aware barrier for MMTk Immix and LXR.
- **#61215**: concurrent Immix through MMTk. The binding reports shadow-stack roots as *transitively pinning*.
- **#63626 (2026-10-16): Julia moved to LLVM 23**, the same LLVM line as tsllvm.

The stock GC is non-moving generational mark-sweep. Julia also ships `src/interpreter.c`, used for top-level thunks and low compile modes.

**Copy (for any precise-root path):**
- Late root placement after optimization.
- Root-slot colouring in perfect elimination order.
- Sinking root stores.
- Guard-page safepoint polls.
- Allocation and barrier intrinsics that are lowered late.

**Problem for tsllvm:** Julia's design needs tracked values to be non-integral pointers. NaN-boxed values are `i64` bit patterns, so they cannot use it directly (see D3).

**Lesson that applies regardless:** LLVM's alias analysis does not know that a call can change header memory. The same hazard applies to RC headers, so `dec`/free/reuse calls must be modelled as writing the header.

### A5. CPython: free-threaded RC, GC, and the JIT decision

**Biased RC in the free-threaded build** [code `Include/object.h:157-165`, `Include/refcount.h`, `Objects/object.c`]:

- **Header (32 bytes, versus 16 with the GIL):** `ob_tid` (owner = TLS base), `ob_flags`, a 1-byte `ob_mutex`, `ob_gc_bits`, `u32 ob_ref_local` (non-atomic; `UINT32_MAX` = immortal), `ob_ref_shared` (atomic; count<<2 plus 2 state bits: default / MAYBE_WEAKREF / QUEUED / MERGED), and `ob_type`.
- **No GC pre-header.** The GC finds objects by walking mimalloc heaps.
- **Cheap owner check.** `_Py_ThreadId()` reads `%fs:0` or `tpidrro_el0`, so the check is one load and one compare.
- **INCREF:** an immortal check by wrap-to-0, then either a plain store (owner) or an atomic add on the shared count.
- **DECREF:**
  - Owner: when the local count reaches 0 it calls `_Py_MergeZeroLocalRefcount` (l.438). If the shared count is also 0 it frees at once; this is the common single-threaded case.
  - Non-owner: `_Py_DecRefSharedIsDead` (l.377) can drive the shared count **negative**, or queue the object to its owner (QUEUED).
- **Merge bug.** gh-157838: a detached owner pinned queued memory; one PyTorch run used 10 GB on 3.14 and 20 GB on 3.14t. PR #157839 (030e913a74, 2026-09-23) lets the queueing thread suspend the owner and merge for it.
- **Immortalization race.** PR #162316 (2026-11-20) handles objects that become immortal while queued (a `sys.intern` race).

**Deferred RC differs from PEP 703's text** [code `Objects/object.c:2821`]. PEP 703 says the two most significant bits of the local count are set. The code instead sets `_PyGC_BITS_DEFERRED` in `ob_gc_bits` and preloads the shared count with `PY_SSIZE_T_MAX/8`. Only GC-tracked objects qualify.

**Mechanisms PEP 703 does not describe:**
- A **tagged evaluation stack** (PRs #118330, #118450, Apr 2024). `Py_TAG_REFCNT=1` means "this slot does not own a reference". `_LOAD_FAST_BORROW` skips the incref entirely, and the GC scans thread stacks to account for the skipped references.
- **Per-thread refcount arrays** for hot shared objects: heap types (#122418), code objects (#125216), and function globals/builtins (#125713). They are indexed by unique id and summed at GC.

**Immortality and QSBR:**
- **Immortality** (PEP 683). In the GIL build, a value of 2^31 or more in the low 32 bits means immortal, with initial value 3<<30 to tolerate drift. The PEP reports a naive 2–3% cost, brought back to neutral with mitigations.
- **QSBR** (`Python/qsbr.c`; PRs #115180, #115367, #115435). Deferred frees of shared container storage, and mimalloc page reuse across size classes gated on quiescence, so that lock-free readers always find a refcount at the same offset.

**Cycle GC** [code `Python/gc_free_threading.c`; `InternalDocs/garbage_collector.md:761-766`]:
- The free-threaded collector is **non-generational** and scans the whole heap with two stop-the-world pauses. The doc says identifying young objects without a full scan "would be more difficult" when objects are found through mimalloc.
- It first runs a "mark alive from roots" pre-pass (`gc_mark_alive_from_roots` l.1385), with software prefetch, and then classic trial deletion.

**Incremental GC reversal:**
- Reverted before 3.13 final (PR #124770).
- Shipped in 3.14.
- **Reverted again in 3.14.5 and 3.15 on 2026-04-16** because of "significant memory pressure in production environments" (discuss 107014). The generational GC was forward-ported in PR #148746 (1575a81bf2), and reintroduction now requires a PEP.

**PEP 779** (Final): the free-threaded single-thread penalty is about 10% (about 3% on macOS), with a 15% target. Memory is 15–20% higher.

**JIT timeline** [discourse, python/peps PRs, code]:

- **2026-06-05:** the Steering Council (discuss 107638) asked for a Standards Track PEP. No new JIT development may land on main until then, bug fixes excepted, and "If no such PEP is accepted within [six months], the JIT code must be removed from the main branch". The deadline is about 2026-12-05.
- **2026-07-03: PEP 836 "JIT Go Brrr"** (python/peps PR #5016).
  - **Proposal.** Switch from trace recording to a method-based frontend, keeping the uop IR and the copy-and-patch backend. The target was ≥20% for JIT plus free-threading.
  - **Measured speedups** (3.15): +6.9% x86-64 Linux, +7.3% aarch64 Linux, +12.6% M3 macOS (with the tail-call interpreter), +4.7% Windows.
  - **The PEP's own learnings:** tracing "yielded no speedups initially in 3.13 and 3.14", and "We do not have a strong pulse on whether the JIT currently benefits larger real-world workloads."
- **2026-10-19:** PEP 836 was **withdrawn** for lack of bandwidth (python/peps PR #5178), not rejected.
- **As of 2026-11-29 the JIT code is still in main** (`Python/jit.c` and `Tools/jit/` at 0423fc6ca4). The last feature commits are 633b6be8f5 and 038495db33 (2026-06-01/04). No removal PR was found.

**Copy:**
- Immortality through a sentinel count, which the increment's wrap check catches for free.
- A borrowed-slot tag bit for the generic tier's frames.
- QSBR-style deferred free of container backing stores, if tsllvm ever adds shared-memory objects.
- If cross-thread objects are ever added: biased RC with a merge path that does not wait on the owner.

**Avoid:**
- A whole-heap, non-generational cycle scan as the only collector.
- Shipping a new GC algorithm without an off switch. CPython reverted the incremental GC twice.

### A6. Ruby ZJIT

**Origins and settings** [code `zjit/`, 1911 commits]:
- Started 2025-02-06 (8e47b6f324, dca2b1ddaf) and was upstreamed from Shopify/ruby.
- Built by default but off at runtime since PR #15368 (2025-12-02).
- Defaults (`zjit/src/options.rs`): call threshold 30, 5 profiled calls, **at most 4 versions per ISEQ**, and **5 exits before invalidation**.

**HIR** (`zjit/src/hir.rs`):
- SSA with block parameters.
- Guards (`GuardType`, `GuardShape`, `PatchPoint`, `SideExit`) refer to a `Snapshot{FrameState}` instruction. A FrameState holds iseq, pc, stack, locals, and a `caller` link for inlined frames.
- **Type lattice:** generated from `zjit/src/hir_type/gen_hir_type.rb` as a **u64 bitset**. Each leaf is a bit and a union is an OR. A `CValue` branch covers unboxed C ints and doubles. A shallow `Specialization` (exact class, object, int or double constant) is packed alongside.
- **Effect lattice:** a parallel bitset (`hir_effect/gen_hir_effect.rb`) that drives load-store elimination and DCE.
- **Invariants:** BOP/method redefinition, constants, tracepoints and so on. Each patches code into a jump to a side exit when invalidated.
- **Pass pipeline** (`Function::optimize`, hir.rs:8089): type_specialize → inline → … → optimize_load_store → fold_constants → clean_cfg → DCE.

**Side exits** (`codegen.rs:3925`, `lir.rs:2991`):
- An exit writes a stack map into a native-stack `JITFrame` and jumps to a shared trampoline. The trampoline calls `rb_zjit_materialize_frames` to rebuild the interpreter frames.
- Exits are deduplicated.
- `exit_recompile` invalidates a method after 5 exits and sends it back to the interpreter for re-profiling.

**2026 redesign:**
- **Lightweight Frames** (PR #16262, c8f97943ef, 2026-03-27). JIT-to-JIT calls write only `cfp->jit_return`. The PR says "we don't expect a speedup… because the increased overhead of exits outweighs the benefit".
- **Stack maps** (PR #17120, db878e0fc1, 2026-06-15). VM stack slots can now be uninitialized, so **CRuby marks them conservatively** (`rb_gc_mark_maybe`) when ZJIT is on. The PR reports 1–2% gains.
- PR #17123, which would have kept locals only in EP memory, was **closed unmerged**. Its motivation was "many bugs" in locals tracking.

**Performance:** Shopify/ruby#1030 (Aug–Nov 2026) shows ZJIT/YJIT at 0.72–1.12× on 16 headline benchmarks on master. ZJIT is behind on 13 of 16.

**Copy:**
- Generated bitset type and effect lattices, which fit an MLIR `js` dialect directly.
- FrameState as an explicit SSA value that guards reference.
- Lazy frame materialization keyed by return address.
- Exit counters with a version cap.

**Avoid:** paying for interpreter-frame fidelity on the fast path. tsllvm owns its frame layout and should design it together with the deopt metadata.

### A7. MMTk: LXR in mmtk-core

**Status** [PR #1508; code `src/plan/lxr/`, `src/util/rc.rs`]:
- **LXR is now in mmtk-core master.** PR #1508 "Simplified LXR GC" (2feeaccb1) was merged 2026-08-19.
- The PR text: "There are many features not included in this version of LXR, such as reference processing". There is no WeakRef or finalization support yet.
- Reviewers merged it partly so CI would track "many years' worth of optimization work". During review it crashed under MemBalancer.
- Follow-ups:
  - #1556: per-commit perf CI.
  - #1568: more spaces.
  - #1572: pinning roots.
  - #1580/#1583: `lxr_object_log`. Julia's heavy use of `object_probable_write` caused a "huge slowdown (10x)" (Cargo.toml comment).
  - #1584: tuning knobs and a fix for the non-moving build.
  - #1622/#1623 (2026-10-27): more non-moving-build fixes, and handling of non-RC objects.

**Mechanism in code:**

- **RC storage.** A side table with **2 bits per minimum-object-size granule**. A count of 3 is stuck (`MAX_REF_COUNT`, `is_stuck`).
- **Mutators never touch counts.** The `LXRFieldBarrierSemantics` (`barrier.rs`) barrier works per field:
  - On the first store in an epoch, it CASes the field's unlog bit.
  - It pushes the *old* referent to `decs` and the *slot* to `incs`.
  - It flushes those buffers to `ProcessIncs`/`ProcessDecs` work packets, with decs deferred to the concurrent bucket when lazy decrements are on.
  - The same `decs` buffer doubles as the SATB buffer during concurrent marking (`should_create_satb_packets`).
- **Born-dead young objects.** Nursery objects start at RC 0. A first increment arms their unlog bits and scans their fields (`scan_nursery_object`, `gc_work/rc.rs`). Objects never incremented are dead without being touched.
- **Pause selection** (`select_collection_kind`, `global.rs`):
  - `RefCount` by default.
  - `InitialMark` (SATB) when predicted mature garbage is at least `TRACE_THRESHOLD`=20% of the heap.
  - `FinalMark` when the concurrent work drains.
  - `Full` on emergency, or when available heap falls below `RC_STOP_PERCENT`=15%.
- **Evacuation.** Cargo features `lxr_no_evac`, `lxr_no_cm`, `lxr_no_lazy` and `lxr_stw` turn parts off. Evacuation needs forwarding bits in the header.

**Implication.** LXR's RC is deferred and coalesced, so `rc==1` is never known while the mutator runs. Perceus reuse needs exactly that. LXR is a model for the **backstop** (SATB sharing the RC log, sticky small counts, born-dead young objects, lazy decrement processing), not for the owned fast path. This confirms synthesis decision D10.

### A8. Spinel (Matz)

**What it is** [code, README, `docs/internals/gc.md`]:
- Ruby → libprism → whole-program fixpoint type inference (`src/analyze*.c`) → one C file → `cc -O2`.
- 29,348 commits since 2026-03-16. Most are by Matz (16,418) and carry `Co-Authored-By: Claude …` trailers.
- The current master is a fresh C implementation. History: C, then Ruby (`ruby-v1`), then a self-hosted Ruby subset (`self-host` branch), then C again.
- The first dated release is `2026.09.12`.

**Values:**
- Monomorphic values are native C types.
- The polymorphic fallback is `sp_RbVal` = `{int tag; int cls_id; union{…} v;}` (`lib/sp_gc.h:67`), a **16-byte tagged struct, not NaN-boxed**. `--warn-widen` reports each widening to this boxed slow path.

**Semantics:**
- `--int-overflow=raise` is the default. It raises on overflow, which diverges from CRuby; `promote` matches CRuby.
- No eval, no `method_missing`, no `define_method` or `send` with runtime names.
- **Threads are supported**: an M:N scheduler, no GVL, a stop-the-world GC.

**GC:**
- Precise, non-moving mark-sweep over size-classed slabs with bitmap mark state.
- **Roots are registered by hand**: `SP_GC_ROOT(v)` pushes `&v` onto a per-worker array and pops it with `__attribute__((cleanup))`.
- A later pass (`gc_frame_build`, `src/codegen.c`) folds function-scoped roots into one frame, because the per-root form cost clang "a third of [its] unoptimised IR".
- The root array holds 65,536 entries. gc.md: "Overflow is silent and drops the root, which is a use-after-free".
- **554 of 29,348 commit subjects mention "root"**, for example 8febec88d ("A block's value is a GC root while an ensure runs before its caller takes it"), e5f66eeec and 1a2f24150.

**Generational mark** (01bc08c85, 2026-08-12):
- A write barrier exists, but the generational mark is **opt-in**. Default-on was reverted: "A nine-benchmark prefix of the LangArena suite corrupts a live Hash with the minor mark on … at least one reference store still goes unrecorded."
- gc.md now presents the choice as a performance trade-off. It gains 5% on a 440 MB stable heap but loses 2.7% on optcarrot and 13% overall on LangArena.

**Value types and numbers:**
- Classes with at most 8 scalar fields, no inheritance and no mutation through parameters become stack structs. README: "1M allocations of a 5-field class drop from 85 ms to 2 ms".
- README, 2026-09-17: about 8.5× geomean over CRuby 4.0.4 `--yjit` on 28 benchmarks, and about 15.2× over the interpreter. The README itself warns that `fib` is constant-folded by gcc. Allocation-bound gcbench gets only 4.9×.

**Copy:**
- Value-type promotion of small non-escaping classes.
- Gated runtime emission.
- The measurement discipline in gc.md: flip one environment variable on one binary, interleave the runs.

**Avoid:**
- **Hand-placed roots in emitted code.** The commit history shows missed roots, one after another.
- A 16-byte poly value.
- Defaults that change semantics.

### A9. LuaJIT Remake and Deegen

**Status** [code; last commit a1275ae, 2025-02-17]:
- The DFG (optimizing) tier was in progress in Jan–Feb 2025:
  - f9b594c: prediction propagation
  - 23f0f37: speculation assignment
  - ba17b63: register allocation and OSR-exit maps
  - 063acdd: "implement dfg backend, no test yet"
- The repo has been dormant since.
- README: "GC is not implemented". It runs on x86-64 Linux only.

**Boxing** (`drt/tvalue.h:90-108`):

| Range (high bits) | Meaning |
|---|---|
| `0000…`–`FFFA…` | double |
| `FFFB FFFF xxxxxxxx` | int32 |
| `FFFC FFFF 0000 00xx` | misc immediates (nil=0, false=2, true=3, XORed with a tag) |
| `FFFF FFFC`–`FFFF FFFE` | pointers |

- Pointers are 4-byte offsets into a **GS-segment heap** (`HeapPtr<T>` = clang `address_space`), which caps the heap at 12 GB. The comment notes that a NOT-decode would lift the cap.
- Truthiness is written as `(v ^ x_mivTag) > 2` so the tag can live in a pinned register.

**Hidden classes** (`runtime/structure.h`):
- A Structure tree with transitions for AddProperty, SetMetatable, PolyMetatable and array-type changes.
- Property lookup uses an O(1) "anchor hash table" scheme (O(√D) insert, maximum depth 254).
- Objects use a butterfly for storage.

**Deegen** (`deegen/`): LLVM passes generate the interpreter, the copy-and-patch baseline JIT, inline-cache lowering, type-check elimination and DFG node implementations from C++ bytecode semantics.

**Copy:**
- One semantics source compiled through LLVM into every tier. For tsllvm, the tiers are AOT-specialized code and compiled generic code.
- An encoding described as data, which drives check elimination.

**Avoid:**
- A 32-bit segment heap.
- Benchmarking with GC disabled.

---

## Part B: Papers (full text read)

The PDFs and text conversions are in the session scratchpad under `papers/<short>/`.

| # | Paper | Verified record | Version read |
|---|---|---|---|
| 1 | Melançon, Feeley, Serrano. *Static Basic Block Versioning* | ECOOP 2024, LIPIcs 313, Art. 28, 28:1–28:27, DOI 10.4230/LIPIcs.ECOOP.2024.28 | DROPS final PDF |
| 2 | Flückiger, Ječmen, Krynski, Vitek. *Deoptless: Speculation with Dispatched On-Stack Replacement and Specialized Continuations* | PLDI '22, pp. 749–761, DOI 10.1145/3519939.3523729 | arXiv 2203.02340v2 |
| 3 | Melançon, Serrano, Feeley. *Float Self-Tagging* | PACMPL 9(OOPSLA2):1620–1646 (2025), DOI 10.1145/3763108 | arXiv 2411.16544v3 (1 Aug 2025) |
| 4 | Reinking, Xie, de Moura, Leijen. *Perceus: Garbage Free Reference Counting with Reuse* | PLDI '21, pp. 96–111, DOI 10.1145/3453483.3454032 | MSR-TR-2020-42 v4 (extended) |
| 5 | Lorenzen, Leijen. *Reference Counting with Frame Limited Reuse* | PACMPL 6(ICFP), Art. 103, 24 pp. (2022), DOI 10.1145/3547634 | published version (MSR copy) |
| 6 | Zhao, Blackburn, McKinley. *Low-Latency, High-Throughput Garbage Collection* (LXR) | PLDI '22, pp. 76–91, DOI 10.1145/3519939.3523440 | author PDF, published layout |
| 7 | Serrano. *Of JavaScript AOT Compilation Performance* | PACMPL 5(ICFP), Art. 70, 30 pp. (2021), DOI 10.1145/3473575 | author PDF, published layout |
| 8 | Arvidsson, Castegren, Clebsch, Drossopoulou, Noble, Parkinson, Wrigstad. *Reference Capabilities for Flexible Memory Management* | PACMPL 7(OOPSLA2):1363–1393 (2023), DOI 10.1145/3622846 | arXiv 2309.02983v1 (extended) |
| 9 | Fallin, Bernstein. *Partial Evaluation, Whole-Program Compilation* (weval) | PACMPL 9(PLDI):324–347 (2025), DOI 10.1145/3729259 | arXiv 2411.10559v1 |
| 10 | Xu, Kjolstad. *Deegen: A JIT-Capable VM Generator for Dynamic Languages* | PACMPL 10(OOPSLA1):1266–1294 (2026), DOI 10.1145/3798246 | arXiv 2411.11469v2 |

All ten were obtained and read; none is UNVERIFIED for content.

**Caveats:**
- For weval, Deegen, Deoptless and Float Self-Tagging I read preprints, so the final numbers may differ slightly.
- The optional Copy-and-Patch paper (OOPSLA 2021, DOI 10.1145/3485513) was **not read: UNVERIFIED**.
- Verona's article number is not in Crossref.

### B1. Static Basic Block Versioning (ECOOP 2024)

**Mechanism.**

- **Input form.** A CFG in which every safety check is an explicit `if typecheck` with a non-returning `fail` arm. Generic operations are pre-expanded inline. For example, `+` becomes: fixnum test → `$fx+?` (returns #f on overflow), else flonum test → `$fl+`, else an out-of-line generic `$+`.
- **Context.** {types: var→lattice element, *including negative facts*; equiv: alias classes of read-only variables; range: intervals}.
- **Driver (Alg. 1).** A BFS worklist of (block, context) versions.
  - When a block has more unmerged versions than `VERSION_LIMIT`, `BlockMergeSome` (Alg. 4) joins the two most similar contexts (heuristic Θ2: the number of variables with identical type). It creates the merged version and redirects every edge into the old ones.
  - Merging is delayed until a version is popped.
  - An Even–Shiloach tree tracks which versions are still reachable.
- **Specialization (Alg. 5–8).** Contexts are threaded through instructions. A test whose outcome is known becomes a goto or a nop. Otherwise it is emitted, the true edge gets `v↦T` and the false edge gets `v↦¬T`.
- **Intervals.** They narrow on comparisons. A `$fx+?` whose result interval cannot overflow becomes `$fx+`. Symbolic bounds like `[[v]]−i` (vector length minus a constant) remove bounds checks, and widening happens inside the merge.
- **Scope.** Intraprocedural only.
- **Pass order.** Gambit runs register allocation before SBBV; Bigloo runs it after.

**Numbers** (i7-7700K; 12 macro and 7 micro benchmarks; R7RS plus the Scheme/JS pairs from Serrano ICFP'21):

| Metric (version limit) | Gambit | Bigloo |
|---|---|---|
| Dynamic type tests removed (2) | 54% | 62% |
| Speed (2) | ~10% faster | ~10% faster |
| Code size (2) | +9% | −19% |
| Code size (20) | worst ~10× (boyer) | macro avg ~1.7× |
| Compile time (2) | worst ~1.5× | |
| Compile time (20) | worst ~22× | |

- The two compilers are SBBV implementations in Gambit and Bigloo; the speed row is the average over the macro benchmarks.
- Higher limits give no extra speed.
- Fewer checks correlate weakly with speed (§4.4.3). The authors *hypothesize* that SBBV matters more when checks are costlier, "such as NaN tagging"; this was not measured.

**Limitations (authors):**
- A rudimentary local merge heuristic.
- No interprocedural versioning.
- A fixed global version limit.
- Widening loses precision.
- Only read-only variables take part in aliasing.

**For tsllvm.** This is an MLIR pass over a CFG in which every JS operation is pre-expanded into tag tests, fast paths and an out-of-line generic call. The context should be {representation-tag bitset including negative facts, hidden-class id, int32 interval with symbolic `len−k` bounds}. Start with a version limit of 2. Merged versions always cover their contexts, so **SBBV itself never needs deopt**. Deopt is only for speculated facts that cannot be proven, such as shape stability across calls.

### B2. Deoptless (PLDI 2022)

**Mechanism** (Ř, an R JIT):

- **IR.** `Checkpoint` is an exit anchor, `Framestate` = pc + stack + env (chained for inlined frames), and `Assume(cond, checkpoint)` is a guard.
- **Lowering (Listing 3).** A guard becomes `br %ok, cont, osr`. The cold `osr` block allocas a FrameState, stores the live values into it, and `tail call @deopt(fs, reason)`.
  - **No statepoints or stack maps.**
  - Exits cost **+30% LLVM instructions** in code size and nothing measurable in peak performance.
- **Deoptless dispatch (Listing 6/7).**
  - A `DeoptContext` = {pc, reason with the offending value's abstract type or target, a stack of at most 16 types, an env of at most 32 (name, type) pairs}, partially ordered.
  - Each function has a sorted dispatch table of **at most 5** continuations, each an OSR-in compilation from the pc with the abstract state pre-seeded.
  - The original function is retained.
  - Feedback at the failing site is marked stale and replaced with the observed type.
- **Soundness pitfall.** Dead-store elimination was the only pass that was unsound for OSR-in continuations, because objects may have escaped before the continuation starts.

**Fallbacks.** The code falls back to the normal deopt (the interpreter) for:
- inlined frames (more than one framestate);
- a failure inside a continuation;
- global invalidation;
- catastrophic deopts;
- states larger than the caps;
- more than 5 continuations.

**Numbers** (i7-6700K):
- With 1 in 10k assumption checks forced to fail at random, the speedup is 1×–9.1×, most above 1.9×, none slower (Fig. 6).
- Memory: median −4%, flexclust +45%.
- The colsum case is 35× faster on stable iterations.
- Against profile-driven reoptimization benchmarks, only RSA improves.

**Limitations (authors):** a synthetic evaluation, no inlined frames, stale-feedback mistakes.

**For tsllvm [extrapolation].** Copy the shape:
- A guard-fail edge goes to a cold block that packs live SSA values into a struct and tail-calls a **precompiled** generic continuation. Each exit needs a resume entry in the generic function, taking the framestate as block arguments.
- A dispatch over a small context, capped at about 5 entries.
- Retain the speculative code.

Ř compiles continuations at run time; tsllvm must emit them ahead of time. Budget about 30% code size for exits. DSE and escape analysis must treat continuation entries as escaped state. Across inlined frames, either do not inline across speculative exits, or synthesize multi-frame generic continuations; Ř did neither.

### B3. Float Self-Tagging (OOPSLA 2025)

**Mechanism.**
- **Base scheme.** 3-bit low tags. Self-tagging is an invertible transform under which "common" doubles land on reserved float tags; every other double is heap-boxed.
- **3- or 4-tag variant:** `enc = rotl(bits,4)`, `dec = rotr`. It covers 0..7e-251 and 1.7e-77..2.3e77; the 4th tag adds Inf, NaN and huge values.
- **1-tag variant:** `rotl(n + ((1+2·tag)<<58), 5)`. It covers all ranges the R7RS float benchmarks use, including 0.0, ±Inf and NaN.
- **2-tag variant (Gambit):** a superset of all f32 values.
- **Tag-set tests:**
  - x86: `bt` with a mask such as 0x1919.
  - AArch64: `lslv`/`cmp`/`bmi`.
  - Portable C: `(1u << (n&31)) & (~0u/0xff*TAG_SET)`, which compiles to `bt`.
- **Hot paths.** Boxing is `movq; rol; bt; jnc alloc`.
- **Negative result (§4.6).** Using low mantissa bits as the tag causes branch-mispredict blowups. The box-or-not decision must be stable over a value's range, not depend on noisy low bits.

**Numbers** (Fig. 9: geomean time relative to **NuN-boxing**, on AMD / Intel / M2 / RISC-V; Bigloo with Boehm GC, Gambit with a copying GC):

| Compiler | Benchmarks | Self-tag (1-tag) | Self-tag (multi-tag) | NaN-boxing |
|---|---|---|---|---|
| Bigloo | non-float | 0.97–1.01 | 3-tag 1.00–1.02 | 1.00–1.06 |
| Bigloo | float | 1.20–1.28 (slower) | 3-tag 1.09–1.19 | **0.84–0.90 (fastest)** |
| Gambit | non-float | 0.87–0.95 | | |
| Gambit | float | | 4-tag 0.90–1.04 | |

- With a nearly empty heap, Gambit's 4-tag is slightly slower than heap-allocated floats, because bump allocation is cheap. Self-tagging wins once about 1 MB of live data is preloaded (Fig. 12).
- Authors: "none of the evaluated encodings is a better alternative overall".

**Limitations (authors):** it cannot represent all floats, it must reserve tags, its benefit depends on the GC and allocator, and the observed ranges come from profiles.

**For tsllvm.** The paper's own data favours NaN-boxing for float-heavy code. Self-tagging is a candidate only if pointer-heavy code dominates. Lessons:
- Never let boxing depend on noisy bits.
- Keep mask constants in registers.
- With RC, a non-moving heap and no bump allocation, avoiding float boxes matters *more*.

### B4. Perceus (PLDI 2021)

**Mechanism.**
- **Precondition: explicit control flow** (§2.7.1). Koka's effects and exceptions compile to explicit results, so dup/drop insertion never sees a non-local exit. Without this, an exception thrown out of `map` would leak values.
- **Calculus λ1.** A borrowed environment Δ and an owned linear environment Γ. dups go as late as possible and drops as early as possible. In a match branch, Γi = (Γ ∪ bv(pi)) ∩ fv(ei) and everything else is dropped at the branch start.
- **Guarantees.** The algorithm is proven sound (Thm 3) and garbage-free (Thm 4), for cycle-free programs.
- **Pipeline (Fig. 1).** Insert dup/drop → drop specialization → push dups into branches and fuse dup/drop pairs. On the `map` fast path, no RC operations remain.
- **Reuse (§2.4, in this paper).** Runs *before* RC. A dead scrutinee in a branch is paired with a same-size constructor: `ru = drop-reuse(xs)`, then `Cons@ru(…)`. If `ru` is non-NULL the fields are overwritten in place.
- **Reuse specialization (§2.5).** Only changed fields are written.
- **Thread sharing (§2.7.2).** A negative RC marks thread-shared objects, so the fast path is one test. Counts above 2^30 become sticky.
- **Cycles (§2.7.4).** **None are collected.** Immutable data cannot form cycles; mutable refs can, and the programmer must break those.

**Numbers** (Fig. 9: AMD 3600XT, Koka 2.0.3 with gcc 9.3):
- rbtree (42M insertions) runs within 10% of C++ `std::map`. Java uses about 10× the memory. The no-opt variant is more than 2× slower.
- On deriv and nqueens (heavy sharing) the optimizations barely help.
- On cfold, no-opt uses 11% *less* memory, because reuse holds memory for later use.
- **Making every RC operation atomic costs 5% (rbtree) to 59% (nqueens).**

**Limitations (authors):**
- No cycle collection.
- Explicit control flow is required.
- The benchmarks are small.
- Borrowing would break garbage-freedom.
- Reuse can raise peak memory.
- Reuse pairs only same-size constructors.

**For tsllvm.** JS violates both preconditions: it has implicit exceptions and mutable, cyclic objects.

What ports:
- Owned/borrowed insertion over SSA.
- Drop specialization for known hidden classes.
- Dup push-down and fusion.
- Reuse tokens for same-size-class allocations, applied after RC (see B5): iterator results `{value, done}`, spread updates, `map`, string builders.
- Sticky counts.

What does not port:
- The garbage-free theorem.
- The no-cycle-collector stance.

Exceptions should be handled with landing-pad drops (cleanup on unwind), not with explicit error returns [extrapolation]. Garbage-freedom then holds only on normal paths.

### B5. Reference Counting with Frame-Limited Reuse (ICFP 2022)

**Mechanism.**
- **Two earlier algorithms and why they fail.** Both run *before* Perceus.
  - Koka's "Algorithm K" yields a NULL token whenever the scrutinee is still live.
  - Lean's "Algorithm D" places reuse after calls, so Perceus inserts `f(dup(xs))`. The whole structure stays alive during `f` and blocks `f`'s own reuse, which can raise peak memory **without bound**.
- **Drop-guided reuse (§3.2).** Run **Perceus first**. Then walk the program tracking statically known cell sizes, which come from match patterns; types are erased, so equal sizes pair even across types.
  - When a `drop x` of known size has a later same-size allocation, rewrite it to `r ← dropru x` and use `C@r`.
  - Free unused tokens in each branch.
  - Heuristic: prefer the same constructor with the most unchanged fields, which helps reuse specialization.
- **Space bound (Thm 4/5).** Extra retained heap at each allocation is at most **c·|E|**, a constant times the evaluation-context (stack) depth. Perceus followed by drop-guided reuse is frame-limited.
- **Borrowing is *not* frame-limited (§4.2).** For that reason **Koka has no automatic borrow inference**; Lean's is not frame-limited.

**Numbers** (AMD 5950X, Koka 2.3.3):
- Drop-guided reuse is always at least as fast as Algorithm K, and up to **1.6×** faster (rbtree).
- rbtree (4.2M insertions) is about 20% faster than C++ `std::map`, about 30% with FBIP.
- On binarytrees, C++ with `monotonic_buffer_resource` takes 0.66× of Koka's time.

**Limitations (authors):** works because cycles are rare in Koka; no cycle collection; needs a statically known size; the frame-limited bound is weaker than safe-for-space.

**For tsllvm.**
- **Ordering rule: RC insertion first, then rewrite drops into reuse.**
- "Known size" comes from hidden-class or size-class facts proven by SBBV. A reused JS cell must also have its shape word rewritten.
- Restrict inferred borrows to frame-limited cases: the callee cannot store the argument, and the caller keeps it alive anyway.

### B6. LXR (PLDI 2022)

**Mechanism.**
- **Heap.** Immix: 32 KB blocks of 256 B lines, thread-local bump allocation into free lines, large objects above 16 KB in a separate space.
- **RC storage.** A side table with **2 bits per 16 B**; 3 means stuck. 4- and 8-bit counts were 2.9% and 3.4% slower. Stuck objects are 0–1% in 16 of 17 benchmarks (batik 6.6%).
- **Mutators do no RC operations.** Only the field-logging barrier runs: on the first write to a field in an epoch, the old referent goes to `decbuf` and the field address to `modbuf`. New objects start "logged", so stores into young objects stay on the fast path.
- **Barrier cost:** 1.6% geomean, 4.6% maximum.
- **Roots** are deferred. At each pause the collector increments the referents of all roots and buffers the matching decrements for the next epoch. This requires **precise root scanning**.
- **Coalescing.** Per epoch: increments first (the new referent of each logged field), then decrements (the old one).
- **Implicitly dead young objects.** An object that gets no increment is dead. Survivors may be copied.
- **Lazy decrements** are processed concurrently after the pause.
- **Backup trace.** A Yuasa SATB trace that shares the barrier. While it runs, RC must not free an unmarked object, so RC marks and scans a dead object before freeing it.
- **Triggers.**
  - Backup trace: a free-block threshold, or predicted mature waste of at least 5% of the heap. The paper says 5%; the code's `TRACE_THRESHOLD` is 20% (A7).
  - Mature evacuation: blocks less than 50% occupied.

**Numbers** (Zen 3 5950X; DaCapo Chopin, 17 benchmarks; compressed oops, weak references and class unloading **disabled**):
- lusearch at 1.3× heap (Table 1): G1 112K QPS / 15.9 ms; Shenandoah 15K / 127.8 ms; **LXR 119K / 13.1 ms**.
- Geomean time relative to G1 at 2× heap (Table 6): **0.958**; h2 1.101, h2o 1.099.
- Median pause 5.0 ms.
- Of reclaimed objects, 94.3% are implicitly dead young objects and 5.1% are reclaimed by the SATB trace.
- Fully stop-the-world mode costs 3% on average and 31% on h2.

**Limitations (authors):** OpenJDK 11 only; no weak references or class unloading; untuned; recursive decrements of large structures; SATB does not scale on list-shaped heaps.

**For tsllvm.** LXR is a *different RC regime* from Perceus; do not mix the two on the same objects. What to take:
- An SATB backstop trace that reuses the store path.
- The mark-before-free invariant while a trace runs.
- Sticky small counts.
- Non-moving Immix-style lines.
- Lazy processing of cascading frees to bound pauses.

### B7. Of JavaScript AOT Compilation Performance (Hopc, ICFP 2021)

**Mechanism.**
- **Pipeline.** JS → Scheme (more than 50 passes) → Bigloo → C → gcc. Code expands 5–10× at each step. Compile times reach minutes; the practical limit is 10–15 kLOC per file.
- **Early passes** remove `var` double-initialization and `let`/`const` TDZ checks, because "these ruin the compiler type analyses".
- **Types.** "Likely type" heuristics with fast/slow code duplication, plus range analysis.
- **Objects.** A `JsObject{__proto__, cmap, elements}`, with *inlined* objects whose slots live in the same chunk. Inlined and non-inlined objects get different hidden classes, so one cmap compare covers both. Constructor sizes are estimated statically and adjusted at run time.
- **Prototype caches.** Any object traversed on a cache miss is marked "is a prototype" forever. A shape change on a marked object invalidates *all* non-own-property caches.
- **ICs.** A static per-module `pcache[]` array, so a check is one load plus a compare; C output cannot patch code.
- **try/catch** is implemented with setjmp, which is slow.
- **Allocation and GC.** Boehm GC, plus a parallel pre-initializing allocator. Optimistic stack allocation of `forEach` closures behind a one-bit guard.
- **eval** runs on Bigloo's interpreter.

**Value encodings measured (§5.1, Fig. 5).** NaN-tagging, Box/Smi and Box/Int53 were all tried. **NaN-tagging was best only on float-heavy almabench and "consistently slower for the other tests"**, because high-bit tags need 64-bit immediates. Hopc chose **Box/Int53 with boxed doubles**.

**Numbers** (Xeon E5-1650):
- JetStream subset: typically 1–2× V8. Float tests are far slower: n-body 5.31 s vs 0.23 s, raytrace 29.77 s vs 1.27 s.
- New suite: bague 4.63 s vs V8 8.78 s; almabench 19.42 s vs 5.44 s.
- Memory: at least 3× less than V8.

**Limitations (authors):** boxed floats, slow regexps, eval through an interpreter, no method inlining, setjmp-based EH, a conservative GC, huge C output. Conclusion: "difficult to conclude anything more than AoT compilers for JavaScript are viable".

**For tsllvm:**
- Remove TDZ checks and hoisting early.
- Encode inline versus out-of-line storage in the hidden class.
- Static IC arrays are the AOT floor.
- Use prototype marking for global cache invalidation.
- **Use zero-cost, table-based EH.**
- **Benchmark NaN-boxing against a pointer-favouring encoding on non-float code early.** Hopc measured NaN-boxing and rejected it.

### B8. Reference Capabilities for Flexible Memory Management (Verona/Reggio, OOPSLA 2023)

**Mechanism.**
- **Heap shape.** A forest of regions, each with one externally-unique *bridge* object. Frozen immutable objects live outside regions. There are no other inter-region pointers, so a closed region has an empty remembered set.
- **Single window of mutability.** Regions are opened in LIFO order with `enter` (active: mutate, allocate, free) or `explore` (read-only).
- **Capabilities:** `mut`, `tmp`, `imm`, `iso`, `paused`, `var`, with a viewpoint-adaptation table (Table 2).
- **iso uniqueness** is kept by swap, bury (destructive read) and enter (borrow). **The one dynamic check:** entering a field-held iso whose region is already open throws.
- **Operations:** `merge`, `freeze`, bridge swapping.
- **Per-region memory strategy** (`new iso<Arena|RC|GC>`). While region R is active, only R's own liveness changes, so:
  - RC needs no operations on paused references;
  - tracing does not follow outgoing references;
  - dropping an iso frees the whole region.
- **Concurrency.** cowns give exclusive access, so there are no atomics and no stop-the-world. Memory management of immutable objects is **out of scope**.

**Numbers:** **none**. The paper is a type system, a formal semantics and a soundness proof (Thm 7.5).

**Limitations (authors):** the single window may be too restrictive; overlapping regions cannot be expressed; immutable-object management is out of scope; programmers must annotate.

**For tsllvm.**
- No user-visible regions for JS/TS.
- Use the *invariant* for per-isolate and per-Worker heaps: no inbound pointers, and transferables move like an iso.
- Put frozen, builtin and snapshot objects in a separate immortal space.
- Escape analysis can give arena allocation for provably local subgraphs.

### B9. weval (PLDI 2025)

**Mechanism.**
- **First Futamura projection** over SSA Wasm. It needs an explicit CFG, support for irreducible CFGs, and a way to declare constant memory.
- **Context intrinsics.** `push_context(pc)`, `update_context`, `pop_context`. The dataflow runs over ⟨block, context⟩ pairs, and a wrong context only degrades to the unspecialized interpreter.
- **Context-specialized duplication.** A worklist with blockmap/valuemap and constant and branch folding, run to a fixpoint.
- **`specialized_value(v, lo, hi)`.** An N-way switch for data-dependent next-pc values.
- **SSA repair** via a "highest same-context ancestor" cut. Naive block parameters were up to 5× larger.
- **State lifting.** `load/store_register`, locals with `flush`, and a virtual operand stack. State must be flushed at GC safepoints and runtime calls.
- **SpiderMonkey integration.**
  - **An interpreter fallback remains for async restarts and exception/error paths.**
  - IC stubs are pre-collected into a corpus built into the binary. Paper: "AOT compilation of JavaScript is possible at this level because ICs push dynamism into late-binding run-time data … rather than code changes."

**Numbers.**
- Toy interpreter: within 1% of native C.
- **SpiderMonkey Octane on Wasmtime: 2.17× geomean over the interpreter with ICs**, up to 2.93× (Richards). State optimizations alone give 1.37×.
- Native Ion is a further **3.86×** beyond the baseline level.
- The SpiderMonkey Wasm binary grows from 8 MiB to 52 MiB, with 350 CPU-seconds of compilation.
- PUC Lua: **1.84×** "on some trivial interpreter-heavy benchmarks" after 3 hours of work.

**Limitations (authors):** no type specialization in AOT, the gap to an optimizing JIT, async and exceptions fall back, large code.

**For tsllvm:**
- The transform is a recipe for specializing generic runtime routines on constant inputs (for example, property-key-constant `Get`) as an MLIR pass.
- **ICs as data with precompiled handler kinds** is the right AOT IC model.
- weval explicitly calls SBBV complementary.

### B10. Deegen (PACMPL OOPSLA 2026)

**Mechanism.**
- **Input.** Per-bytecode C++ semantics written against Deegen APIs (`Return`, CPS `MakeCall`, `EnterSlowPath`, `ThrowError`, …).
- **The boxing scheme is user-described** (App. A.2):
  - base types form a lattice, and type masks are built with `tsm_or`/`tsm_not`;
  - checker tuples ⟨S, check, decode, encode, cost⟩;
  - strength-reduction rules ⟨P, Q, r⟩.
- **Type-based optimization A(f, p) (§5.1).** For each tuple of base types, replace checks with constants, run SCCP, union the reachable types per check, and fold or strength-reduce. It splits the fast path from the AOT slow path. All of this happens at **build time**.
- **Generic IC (§5.2).** An idempotent key→state function λi plus a cheap effect λe.
- **Tag registers.** Pinned boxing constants.
- **NaN-check fusion.**
- **Interpreter and baseline JIT.** The interpreter uses `ghccc` tail calls with 6 pinned VM registers. The baseline JIT is copy-and-patch, with polymorphic ICs through `callbr`/asm-goto and assembly post-processing.
- Slow paths are AOT code. OSR exit and the optimizing JIT are future work.

**Numbers** (i7-12700H; 44 benchmarks; **GC disabled in all VMs**):
- Interpreter: +179% over PUC Lua and +31% over LuaJIT's interpreter.
- Baseline JIT: +360% over PUC Lua, **33% slower than LuaJIT** on average, faster on 13 of 44.
- 19.1M bytecodes/s compiled.

**Limitations (authors):** no GC integration; x86-64 only; 8-byte boxing only; no optimizing tier.

**For tsllvm:**
- **Describe the encoding as data** (lattice, checkers, costs) and drive SBBV and check elimination from it.
- Derive each runtime helper's fast and slow variants from one definition with per-type-tuple SCCP.
- Write ICs as λi/λe.
- Pin tag constants.
- Do not rely on `ghccc`, `callbr` or assembly post-processing without re-verifying them on LLVM 23.

---

## Part C: Corrections to 02/03

### 02-papers-2020-2026.md

1. **Float Self-Tagging.**
   - "Up to 2.4× (Scheme) and 3.6× (JS, Hopc) … no slowdown elsewhere" is wrong. The published (v3) text has **no JavaScript evaluation**.
   - Bigloo self-tagging is **1.09–1.28× slower than NuN-boxing** on float benchmarks, and NaN-boxing is fastest there.
   - The v1 abstract said 2.3× and 2.7×, against heap-allocated floats. 02's figures match neither version.
   - "Strong candidate for the default JSValue encoding" is not supported.
   - Venue: PACMPL 9(OOPSLA2):1620–1646, DOI 10.1145/3763108.
2. **Hopc.**
   - There is no "occupancy-based type predictor" in the paper.
   - Hopc *measured NaN-tagging and rejected it*: it was slower except on float-heavy code. Hopc uses Box/Int53 with boxed doubles.
   - Float tests run up to about 25× slower than V8.
3. **Deoptless.** Ř still falls back to the interpreter for inlined frames, recursive failures, global invalidation and more than 5 continuations. Continuations are JIT-compiled. "Fits AOT" is an extrapolation.
4. **LXR.**
   - RC is deferred and coalesced by the collector; mutators only run a barrier (1.6%).
   - LXR copies objects.
   - The throughput gain is 4% geomean over G1 at 2× heap, and G1 wins on h2 by 10%.
   - 02's "compiler-inserted RC + LXR-style concurrent trace" joins two regimes LXR does not combine. "MMTk provides it as a library" is now true for a *simplified* LXR (merged 2026-08-19) that has no reference processing.
5. **Frame-limited reuse.**
   - The bound is c × stack depth, not a constant factor of the garbage-free peak.
   - Reuse runs *after* Perceus.
   - Koka has no automatic borrow inference *because* borrowing is not frame-limited.
6. **Perceus.** It requires explicit control flow and has no cycle collector. All-atomic RC costs 5–59%. Pages 96–111. "Reuse turns `{...obj, x:1}` into in-place update" is an extrapolation.
7. **weval.** The interpreter fallback remains for async and exceptions. Lua's 1.84× is on trivial benchmarks. Venue: PACMPL 9(PLDI):324–347.
8. **Deegen.** "Close to LuaJIT's optimizing JIT" means 33% slower on average, with GC disabled everywhere. Venue: PACMPL 10(OOPSLA1):1266–1294.
9. **SBBV.**
   - "Little change in code size" is wrong: limit 2 gives +9% (Gambit) and −19% (Bigloo), and limit 20 reaches up to 10×.
   - The implementation is intraprocedural.
   - Check reduction correlates weakly with speed.
10. **Verona.**
    - There is no performance evaluation.
    - Capability annotations are required.
    - Mapping it onto JS isolates is an extrapolation.
    - Pages 1363–1393. "Article 270" is not verifiable in Crossref.
11. **Lean** (02:214, 02:416). There is no "ST/MT bit". The thread mode is the **sign of the 32-bit `m_rc`**: positive single-threaded, negative multi-threaded, 0 persistent. Unique is 1. Since Feb 2026 the RC, borrow and reuse passes live in LCNF, not `Compiler/IR`.
12. **Koka** (02:201-206). Koka does **not** infer borrows: they are `^` annotations, and `--binference` is never read. Only Lean infers borrows. 02 also omits Koka's separate reuse-specialization pass.
13. **Nim ORC** (02:272, 02:448). The per-object `maybeCycle` optimization is disabled as "Still incorrect". ORC became generational in Oct 2026 (#26305). YRC exists (#25495). Add the adaptive threshold, the `rcSum==edges` shortcut and the re-entrancy guard.
14. **CPython BRC** (02 §4).
    - The shipped deferred RC uses `ob_gc_bits` plus a huge preloaded shared count, not "two MSBs of ob_ref_local".
    - There are also tagged stackrefs (a no-ownership bit) and per-thread refcount arrays.
15. **Missing from 02:** RC overflow is a security bug class. Lean #14838 (2026) adopted Koka's sticky counts after a reported use-after-free.

### 03-projects-landscape.md

1. **CPython JIT** (03:16, 03:111-112, table row 219).
   - "~8–9% x86-64, ~12–13% Apple silicon" came from secondary blogs. PEP 836's appendix gives +6.9% x86-64 Linux, +7.3% aarch64 Linux, +12.6% M3 macOS (with tail calls) and +4.7% Windows.
   - "Being removed" needs precision. The SC froze JIT work on 2026-06-05 with a six-month window ending about 2026-12-05. PEP 836 was *withdrawn* (2026-10-19), not rejected. **As of 2026-11-29 the code is still in main**, and no removal PR exists.
2. **ZJIT** (03:180).
   - "Flushes locals before every effectful op" is outdated: Lightweight Frames (#16262) and stack maps (#17120) replaced it, at the cost of conservative VM-stack marking.
   - "Plans to recompile from exit profiles" is wrong: it is implemented (5 exits, 4 versions).
   - It is behind YJIT on 13 of 16 headline benchmarks.
3. **Julia** (03:193, 03:235). "No interp in prod" is wrong: `src/interpreter.c` exists. Julia also has MMTk Immix and concurrent Immix (#61215) and moved to **LLVM 23** (#63626).
4. **Nim** (03:195). The same ORC corrections as 02 #13.
5. **Koka/Lean** (03:196). Same as 02 #11–12.
6. **Spinel** (03:183, table 233).
   - "No threads" is wrong: M:N threads with no GVL are supported.
   - "11.6× vs miniruby" is outdated. The README now gives about 8.5× over YJIT and about 15.2× over the CRuby 4.0.4 interpreter (28 benchmarks, 2026-09-17).
   - "Own GC" is precise, non-moving mark-sweep with hand-registered roots; the generational mark was reverted to opt-in (01bc08c85).
   - The poly value is a 16-byte tagged struct.
   - Integer overflow raises by default.
   - The compiler is now written in C.
7. **LuaJIT Remake / Deegen** (03:169, table 227).
   - "PLDI 2025" is wrong. The venue is PACMPL 10(OOPSLA1) (2026); a 2025 PLDI citation in weval refers to an anonymous submission with a different title.
   - The table's "GC" column is wrong: LJR has **no GC**, and every benchmark ran with GC disabled in all VMs.
   - "No optimizing tier yet" is still true, but a DFG tier was partly written (Jan–Feb 2025), and the repo has been dormant since 2025-02-17.
   - The boxing is a custom NaN-box with 32-bit GS-relative pointers and a 12 GB heap cap.
8. **03:15** ("no existence proof of an interpreter-free, spec-faithful compiler"). Still true by this evidence:
   - Hopc uses an interpreter for eval.
   - weval falls back to an interpreter for async and exceptions.
   - Deoptless falls back for inlined frames.
   - Julia ships an interpreter.

---

## Part D: Concrete design decisions for tsllvm

Each decision gives its evidence. "Benchmark gate" means the decision must be re-checked by measurement before v1.

### D1. Value encoding

1. **A 64-bit boxed `JSValue`, described once as a data table** (Deegen App. A.2 style): base-type lattice, checkers with costs, and strength-reduction rules.
   - The SBBV pass, the type-check elimination pass, the runtime C headers and the GC scanner are all generated from this table.
   - Evidence: Deegen §5.1; Hopc's and Float Self-Tagging's contradictory encoding results. The table makes the encoding swappable.
2. **Default encoding: the pointer-favouring NaN-box family (JSC-style "NuN-boxing").**
   - **Layout:**
     - Heap pointers raw, with the top 16 bits zero.
     - int32 under a dedicated high tag.
     - Doubles stored with a 2^49 offset, so every double, including the canonical NaN, sits above the pointer and int ranges.
     - Misc immediates (undefined, null, true, false, empty/hole) in a reserved low page.
   - **Why:**
     - RC inc/dec, hidden-class checks and property loads on boxed values are the hottest boundary operations in an RC system. With raw pointers, "is heap pointer" is one unsigned compare and the decode is free.
     - Hopc measured high-tag NaN-tagging as slower on non-float code.
     - FST Fig. 9 shows NaN-boxing beating NuN by only 10–16% on float code, and specialized SBBV code holds raw f64 anyway.
   - **Benchmark gate:** the classic NaN-box (raw doubles) and FST's 2-tag self-tagging, both from the same table.
3. **Canonicalize NaNs on every double that is boxed from arithmetic.** It is needed by both encodings, and LJR's checkers rely on a pure NaN.
4. **Never make the box/no-box decision depend on noisy bits** (FST §4.6). Pin large tag constants in SSA values that stay live across loops, or in registers (Deegen tag registers). Add LLVM peepholes for NaN-check fusion.
5. **Specialized code works on unboxed i32/f64/ptr** (SBBV versions). Encode and decode happen only at version boundaries, heap stores into tagged fields, and generic calls.

### D2. Object model

1. **Header word 0 (8 bytes): `{ i32 rc; u32 shape_id }`.**
   - `shape_id` indexes a per-isolate shape table. The 32-bit id keeps the header at one word.
   - Shape checks are a 32-bit compare against an immediate. A static IC array is the AOT floor (Hopc §5.2).
2. **Hidden classes (shapes) carry per-field representations:** `tagged | int32 | f64 | heap-ptr | acyclic-ptr`.
   - A field's representation can only widen. Widening creates a new shape and migrates instances [extrapolation; standard V8 practice, not verified here].
   - The shape also records: inline-versus-out-of-line slot storage (Hopc: one compare covers both), is-prototype (Hopc global invalidation), frozen/sealed/extensible, and **may-be-cyclic**.
3. **may-be-cyclic is computed per shape, not per type** (Nim `canFormAcycle`, adapted). A shape with no `tagged`/`heap-ptr` fields, or whose pointer fields can only hold strings, bigints or ArrayBuffers, is acyclic. Acyclic shapes never become cycle-collector candidates.
4. **Single-chunk inline objects with a statically estimated slot count**, adjusted at run time (Hopc). Elements are stored separately with their own representation (packed i32 / f64 / tagged / holey).
5. **ICs are data:** {shape_id, offset/handler-kind} in per-site static arrays. Every handler kind is precompiled (weval's IC corpus, Deegen λi/λe). No run-time code generation is needed in AOT mode.
6. **Exceptions use zero-cost table EH,** and RC drops go in landing pads. setjmp was a top slowdown in Hopc, and Perceus's explicit-result alternative taxes every call.

### D3. Memory manager

1. **Allocator.** Per-isolate, non-moving, size-segregated pages (mimalloc-style, as Koka and CPython use) with Immix-like line reclamation as an option (LXR §3). No relocation, so interior and raw pointers stay valid.
2. **RC encoding, written as one header file and model-checked before shipping** (Lean #14910; Koka 7045f95b and Lean #14838 both shipped wrong encodings for years):
   - **Unique = 0**, stored value N = N+1 references. The drop fast path is `rc <= 0 ? cold : rc-1` and dup is `rc < 0 ? cold : rc+1` (Koka kklib.h:752-812).
   - **Negative values** are reserved: a "shared" band (unused in v1, because JS isolates share no objects), a sticky band, and `INT32_MIN` = immortal.
   - **All intrinsics, builtin prototypes, atoms, shapes and snapshot objects are immortal from birth** (Koka statics, CPython PEP 683, Koka's 2026 global-singleton bug).
   - **Overflow saturates** to sticky, never wraps.
   - **Non-atomic in v1.** Atomic RC cost 5–59% in Perceus.
3. **Compiler RC pipeline** (MLIR, after SSA and SBBV, in Lean's order from `Passes.lean:144-159`, with B5's ordering fix):
   1. Borrow inference. Lean-style: everything starts borrowed, and parameters are demoted to owned for tail calls, stores and reuse targets. **Restricted to frame-limited cases**, and derived borrows only when no aliasing store or call can intervene (JS mutability).
   2. Boxing.
   3. Perceus dup/drop insertion with reverse liveness.
   4. Drop specialization by known shape.
   5. Dup push-down and fusion.
   6. **Drop-guided reuse** over size classes, rewriting the shape word on reuse.
   7. Reuse specialization (store only changed fields).
   8. Non-duplicating hot/cold join-point expansion (Lean #12665).
   9. Per-block inc/dec coalescing (Lean #13136).
   10. Shape-specialized dec (Lean #13788).

   Ship a `markLinear`-style debug mode (Lean #15052) that asserts reuse fired where tests expect it.
4. **The compiler must model RC calls as clobbering header memory.** LLVM forwarded GC tag loads across safepoints in Julia (#59547). Mark `dec`/free/reuse as writing the header (intrinsics with explicit memory effects), and never let LLVM treat header bits as ordinary memory across a call that can free.
5. **Freeing** is stack-less (pointer reversal through a header byte; Koka `kk_block_drop_free_recx`). Cascades longer than a budget go to a lazy-decrement work queue drained at safepoints, which bounds pauses (LXR lazy decrements).
6. **Cycle collection** comes first among the backstops. It is Nim-ORC-style synchronous trial deletion:
   - Candidates are buffered on dec-to-nonzero, only for may-be-cyclic shapes.
   - The colour and buffered bits live in a **side bitmap** (LXR-style side metadata), so the header stays 8 bytes and the RC fast path stays one compare.
   - Unregistration is O(1) through a buffer index kept in a side table.
   - Also from ORC: the adaptive threshold, the `rcSum == edges` shortcut, the re-entrancy guard (#22927), and generational epochs (#26305: age 3, epoch 64).
   - Consider YRC's capture → SCC → commit structure, which never mutates the heap, so it can be made incremental later.
   - **This needs no stack maps.** Every stack reference is either counted or borrowed from a counted one, and trial deletion only reasons about heap-internal edges.
   - Closures, promises and async continuations are must-handle cases (Nim's docs say async leaks under ARC).
7. **Tracing backstop** (for sticky counts and for cycles ORC misses inside an epoch):
   - Precise heap scanning, driven by per-field shape representations.
   - For stack roots in v1: **conservative scanning of native stacks**. The heap is non-moving, so a false root only retains memory.
   - **Dissent, recorded:** one sub-review recommends precise maps from day one (ZJIT's conservative marking is a cost; Spinel's hand-rooting is a bug farm). The resolution is to make precision a compiler responsibility:
     - The emitted code never hand-registers roots, which avoids Spinel's failure mode.
     - If precise roots are needed, use Julia's late-lowering design (non-integral pointer address spaces in IR, perfect-elimination-order slot colouring, sunk root stores, guard-page polls), not LLVM statepoints, which exist for relocating collectors.
     - Because NaN-boxed values are `i64`, a precise scheme requires keeping boxed values as an opaque type until late lowering [extrapolation].
   - Run the trace SATB-style, sharing the store path. The old-value `dec` in a store doubles as the SATB log, as LXR's `decs` buffer does. While a trace runs, RC must mark before free.
8. **Ship a simple stop-the-world fallback behind a switch.** CPython reverted the incremental GC twice, and Spinel reverted generational marking. Interleave benchmark runs, and flip one environment variable on one binary (Spinel gc.md).
9. **Do not adopt MMTk LXR as the core** (confirms D10). Its RC is deferred and coalesced, so `rc==1` is unknown to mutators and Perceus reuse becomes impossible. The merged version has no reference processing, and its default configuration evacuates. It is a benchmark baseline and a design source for D3.6 and D3.7.

### D4. Specialization and deopt

1. **SBBV** (B1), version limit 2–4, intraprocedural first. Contexts are ZJIT-style generated **bitset type lattices** plus an effect lattice, alongside a shape-id specialization and int32 intervals with symbolic `len−k` bounds.
2. **Speculation that SBBV cannot prove** (shape stability across calls, prototype-chain stability) uses Deoptless-shaped exits:
   - a cold block packs live SSA values into a framestate struct and tail-calls a **precompiled resume entry of the generic function**;
   - ZJIT-style FrameState values, chained for inlined frames;
   - exits deduplicated;
   - a per-site exit counter that, after N exits (ZJIT uses 5), patches the call-site IC data to route to the generic version permanently.
   - No interpreter at any step.
   - Budget about 30% code size for exits (Deoptless).
   - Treat resume entries as escape points for DSE.
   - Start by not inlining across speculative exits; Ř never solved multi-frame deoptless.
3. **Derive the generic tier and the runtime helpers from one semantics source,** by type-tuple SCCP at build time (Deegen §5.1) and context-specialized partial evaluation for constant inputs (weval). This is the defence against semantic drift between tiers.

---

## Appendix: where things are

The session scratchpad holds the detailed per-repo and per-paper notes: `notes-repos-1.md` (Koka, Lean, Nim, Julia), `notes-repos-2.md` (CPython, ZJIT), `notes-repos-3.md` (MMTk, Spinel, LJR) and `notes-papers.md`. It also holds the clones under `clones/`, the PDFs and text under `papers/`, and the PEP texts under `peps/`.
