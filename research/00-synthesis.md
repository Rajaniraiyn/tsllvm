# tsllvm — research synthesis and proposed architecture

Sources: `01-llvm-mlir-features.md`, `02-papers-2020-2026.md`, `03-projects-landscape.md`, `04-open-questions-fable.md`, `04-open-questions-codex.md`. Claims here inherit those files' citations and UNVERIFIED marks. Date: 2026-11-29.

## Current plan (2026-12-01)

The plan after the first checkpoint release (`v0.1.0-checkpoint`, `a370d447`) is in the [roadmap](design/roadmap.md). The [post-checkpoint survey](05-post-checkpoint-survey.md) holds its evidence:
- release measurements against Node
- hand-rolled code versus mature alternatives
- Intl, Temporal and time zones
- engine techniques and RegExp strategy
- Web APIs and concurrency
- systems profiles
- the memory page layer and leak rules
- Wasm hosting
- large real projects

Where the roadmap conflicts with the milestones below, the roadmap wins.

## 0. Revisions after source-verified research (2026-11-29)

Three reports in `research/verified/` checked the earlier claims against code, git history, PR diffs, issues, Discourse threads and the full text of papers. The decisions below replace the matching ones in section 2.

| Was | Now | Evidence |
|---|---|---|
| D6: put boxed values in LLVM 23's `b64` byte type to fix NaN-boxing provenance | The byte type is in 23 (`80f2ef7`) and in the MLIR LLVM dialect as `!llvm.byte<N>` (`e559d43`), but it has no masking operation, and a bitcast to `ptr` keeps provenance only when every bit came from that pointer. Use it for **value memory slots** and with a **JSC-style encoding that stores pointers as raw bits** (doubles are offset). Keep arithmetic and tag tests in integer SSA. Classic NaN-boxing and self-tagging stay as alternatives in the same data-table definition, to be measured. | 11 §1, 12 |
| D6: Float Self-Tagging looks fastest | The paper has no JavaScript evaluation, and NaN-boxing was fastest on floats there. Hopc measured NaN-boxing and rejected it. Benchmark before deciding. | 12 |
| D9: a non-integral `u` address space for GC refs | RS4GC selects GC pointers through `GCStrategy::isGCManagedPointer`, not the DataLayout. Use an **integral `addrspace(1)` with our own GC strategy**; marking it non-integral only loses optimizations. Statepoints have about 10 unfixed crash bugs (Oct 2026) and run only on x86-64 and AArch64. Start with conservative native-stack scanning plus a shadow stack, and switch to Julia-style late lowering if precise roots become necessary. | 11 §2–3, 12 |
| D8: Perceus RC with borrow inference | Koka *doesn't* infer borrows (its `--binference` flag is never read); Lean does. Use **Lean's pass order** (insert RC, then rewrite for reuse, as the frame-limited reuse paper requires). Counts saturate to sticky, as both Koka and Lean ended up doing after overflow bugs. The header is `{i32 rc, u32 shape_id}`, and each shape carries a may-be-cyclic flag. | 12 |
| D10: LXR as a benchmark | LXR's counts are deferred, so it can never know a count is 1 at run time, which rules it out as the core. It's a good model for the tracing backstop. Cycles are handled ORC-style with trial deletion first (Nim's per-object `maybeCycle` shortcut is disabled upstream as incorrect). | 12 |
| D8 and D10 implementation order | The first heap milestone uses non-moving mark-sweep at proven native safepoints. Field descriptors identify edges for tracing. Per-shape cycle metadata belongs to a future cycle-candidate mechanism, since tracing never uses it. Local value promotion remains a compiler proof. Revisit ownership and reuse when measurements identify a need. | [Native heap design](../docs/gc.md) |
| D12: an ORC ReOptimizeLayer JIT tier | It redirects only functions that ORC itself compiled, profiles the first version only, has no on-stack replacement, and has one unit test. orc-rt is experimental and has no reoptimize support. Treat it as a starting point that we'll extend, not as a finished tier. | 11 §4 |
| D13: coroutines with `coro_elide_safe` | MLIR can't express it: call attributes become string attributes, and the pass checks the enum. Add a small **translation hook** that emits the attributes MLIR can't express yet (`coro_elide_safe`, `preserve_none`, which is main-only). | 11 §5–6 |
| D13, §3.3 host layer and async design §2/§5: LLVM switched resume and a libuv-backed host scheduler | Use a common typed one-shot suspension IR with custom MLIR frame splitting, direct CFG or fused execution under closed-world proof, and one native ready dispatcher per isolate with observable Node admission rules and direct OS adapters. | [Unified native execution substrate](design/execution-substrate.md) |
| 3.1: JSIR as the base `js` dialect | **Not a fit.** It has a single `any` type, string-named variables and no TypeScript, depends on Babel and QuickJS, and its RFC got no maintainer reply. Keep our own dialect. | 11 §8 |
| Ownership-based buffer deallocation as the model | It handles memrefs only, and its header says explicit-CFG loops produce invalid code. Instead, **implement upstream mem2reg/SROA interfaces** on `dyn.local`/`dyn.load`/`dyn.store`. | 11 §7 |
| TypeScript types from the TS 7 checker | **tsrs** (oxc-project's Rust port of the TS 7 checker) has its own parser and AST and doesn't use oxc. It allocates everything in a never-freed arena with a fixed 32 GiB reservation and has no stable embedding API. Run it as a **pinned child process** that emits a table of (file, span) → hint, used only for guarded speculation. CI runs every test with hints on, off, and deliberately wrong. Plain JS gets little from it (`any`), so our own inference carries untyped code. | 10 |
| Field landscape (§1) | Bun AOT merged in PR #45631 (not yet stable). scriptc now loads Node/V8 in-process for packages it can't compile. Porffor reports 96% on test262, partly by compiling literal eval strings ahead of time. None of the seven projects handles runtime `eval` without an interpreter, an embedded engine or a throw. | 10 |
| Deopt (D4) | Deoptless and weval both *keep* interpreter fallbacks. We take only the exit shape: Deoptless-style exits into **precompiled generic resume entries** with exit counters, plus ZJIT-style recompilation after N exits. | 12 |
| Shared infrastructure for objects, modules and execution | Use shared slot and layout contracts, dependency guards and an intrinsic registry, explicit completions and native continuation frames, and D1 semantic link summaries. Preserve binding, exotic object, loader and host scheduling semantics at their entry points. | [Shared core design](design/unified-core.md) |
| Slot, layout, specialization and ownership facts | Use composable facts on SSA values, logical slots, allocations and access plans. Derive scoped proofs from JS semantics, analysis or successful shared predicates. Use TS and profile predictions to place guards, and emit LLVM contracts only for proven native storage, effects and lifetimes. | [Value facts design](design/value-facts.md) |

Built-ins and the Node standard library use native implementations with compiler
intrinsics and a host layer. See [the product architecture](../docs/product.md#native-built-ins).

### Implementation on main

The records below describe main at `3a1ce22f`. The decisions and milestones
in later sections describe the architecture the project is building toward.
The [design drift audit](design-drift.md) records missing pieces and fixes.
The [measurement record](measurements.md) links conformance, executable
size, runtime performance and CI throughput to their tested revisions.

| Contract | Current implementation |
|---|---|
| Intrinsic identity and guards | The manifest generates stable entries for native dispatch and materialization, including typed-array constructors. Original-state checks track relevant property and prototype writes. On a guarded miss, the shared checked-call path uses the evaluated callee, receiver and arguments. Representation checks use local tag and layout facts. [#47](https://github.com/Rajaniraiyn/tsllvm/pull/47), [#60](https://github.com/Rajaniraiyn/tsllvm/pull/60), [#188](https://github.com/Rajaniraiyn/tsllvm/pull/188), [#189](https://github.com/Rajaniraiyn/tsllvm/pull/189) |
| Slots, values and layouts | Binding facts select TDZ checks, capture copies or cells, and native scalar and String storage. Exact int32 loops can transfer to compiled f64. Private slot proofs supply LLVM TBAA, and runtime effects survive selective import. The shared C/C++ layout and typed root tables trace cells, objects, module storage and suspended frames. Address-stable collection runs at certified Linux host and entry-loop boundaries. [#91](https://github.com/Rajaniraiyn/tsllvm/pull/91), [#95](https://github.com/Rajaniraiyn/tsllvm/pull/95), [#195](https://github.com/Rajaniraiyn/tsllvm/pull/195), [#201](https://github.com/Rajaniraiyn/tsllvm/pull/201), [#203](https://github.com/Rajaniraiyn/tsllvm/pull/203), [#307](https://github.com/Rajaniraiyn/tsllvm/pull/307) |
| Pay for use | The backend scans program roots for dispatch entries, realm bindings and prototype families before whole-runtime internalization. RegExp demand can omit the standalone compiler archive. Intl links provider code and service data for surviving provider references. Primitive locale lookup through dynamically produced property names still needs target-aware demand. [#78](https://github.com/Rajaniraiyn/tsllvm/pull/78), [#88](https://github.com/Rajaniraiyn/tsllvm/pull/88), [#253](https://github.com/Rajaniraiyn/tsllvm/pull/253), [#342](https://github.com/Rajaniraiyn/tsllvm/pull/342), [#461](https://github.com/Rajaniraiyn/tsllvm/pull/461), [#476](https://github.com/Rajaniraiyn/tsllvm/issues/476) |
| Link view | ESM aliases and namespaces read live exporter storage. Finite CommonJS edges use the native loader cache, including prelinked records for ESM consumers and the appropriate snapshot semantics. Package summaries remain a design. [#95](https://github.com/Rajaniraiyn/tsllvm/pull/95), [#267](https://github.com/Rajaniraiyn/tsllvm/pull/267), [#313](https://github.com/Rajaniraiyn/tsllvm/pull/313), [#344](https://github.com/Rajaniraiyn/tsllvm/pull/344), [#382](https://github.com/Rajaniraiyn/tsllvm/pull/382) |
| Execution substrate | The C++ splitter builds typed native frames and resume entries. Promise reactions serve ordinary await, async generators, async cleanup and top-level await. Module evaluation records own async dependency ordering. The host admits ticks, microtasks, timers, immediates and foreground cleanup at its checkpoints. Fatal primitive excerpts use throw-site provenance, while logical stack PCs lower to discardable source records. Full JS stack capture, general OS completion providers and workers remain design work. [Execution substrate](design/execution-substrate.md#implementation-on-main) |
| Dynamic source | Supported statically resolved eval and Function-family source is compiled ahead of time. Direct eval sees caller binding cells, strictness and applicable execution context. Indirect eval uses realm Script semantics. Source and target proofs include nested source, recognized aliases and supported forwarding. Unbounded native runtime compilation remains open, and opaque calls can still reach runtime rejection. [#69](https://github.com/Rajaniraiyn/tsllvm/pull/69), [#77](https://github.com/Rajaniraiyn/tsllvm/pull/77), [#93](https://github.com/Rajaniraiyn/tsllvm/pull/93), [#99](https://github.com/Rajaniraiyn/tsllvm/pull/99), [#146](https://github.com/Rajaniraiyn/tsllvm/issues/146) |
| CI economy | Path and stack planning shares compiler artifacts across selected jobs. Drafts skip automated tests until labeled or dispatched. Matching build-input blobs can reuse a compiler package, and Linux conformance uses a precompiled runtime with selective imports. PRs run a fixed Test262 sample and add targeted RegExp or provider-backed Intl coverage. Corpus CI compares selected TypeScript workloads across hint modes. Automatic PR CI gates on the latest completed main result, with a repair override. Daily full Test262 and corpus runs feed the ratchet. [#464](https://github.com/Rajaniraiyn/tsllvm/pull/464), [#306](https://github.com/Rajaniraiyn/tsllvm/pull/306), [#75](https://github.com/Rajaniraiyn/tsllvm/pull/75), [#102](https://github.com/Rajaniraiyn/tsllvm/pull/102), [#118](https://github.com/Rajaniraiyn/tsllvm/pull/118), [#128](https://github.com/Rajaniraiyn/tsllvm/pull/128), [#399](https://github.com/Rajaniraiyn/tsllvm/pull/399) |

## 1. Where the field is (Nov 2026)

No existing system is both spec-faithful and interpreter-free:

| System | Spec fidelity | Interpreter/VM kept? | Notes |
|---|---|---|---|
| Bun AOT (canary) | high | yes: JSC runtime + LLInt for eval | no-deopt compiled fallback paths, TS types guide but never remove checks |
| Perry | ~97% Node tests (self-reported) | yes: "linked interpreter" for eval | freezes builtin prototypes; `__proto__ =` ignored |
| scriptc (Vercel Labs) | deviates (UTF-8 strings, key order) | quickjs-ng originally; status unclear | RC + cycle collector, LLVM-only since v0.2.0; slow on untyped code |
| Static Hermes | high | yes (Hermes VM, Hades GC) | sound typed mode changes semantics |
| Porffor | ~50–55% test262 | no | proves interpreter-free is possible, not yet complete |
| Hopc (research) | high | (UNVERIFIED for eval) | closest research design: AOT guarded fast paths + compiled fallbacks |

tsllvm's target is the empty cell: test262/Node-faithful and no interpreter. The research says each needed piece exists separately; nobody has combined them.

Two deviations seen in competitors that tsllvm must not copy: freezing builtin prototypes (Perry, Bun AOT) and changing string encoding or key order (scriptc). Handle prototype mutation with watchpoint cells instead (§3.4).

## 2. Decisions

| # | Decision | Basis |
|---|---|---|
| D1 | Closed-world release builds made of separately compiled, cached package artefacts + summary-driven semantic linker (ThinLTO-shaped); dev builds skip the whole-program phase | Fable + Codex agree; Native Image PLDI 2024 for scalable analysis |
| D2 | Mutable JS state is always treated as open, even in closed-world; global assumptions are explicit watchpoint cells | Codex |
| D3 | TS types are profitability hints only; proofs come from shapes (with per-field representations), ranges, effects and guards; mismatches never throw | Fable + Codex; Static Python 2023; Deep vs Shallow PLDI 2022 |
| D4 | Guard failure continues in compiled generic code. Stage 1: guards at entry/loop preheaders, failure = call generic version. Stage 2: Deoptless-style mid-function side exits carrying values + ownership | Fable (stage 1), Codex (stage 2); Deoptless PLDI 2022; Bun AOT |
| D5 | Static BBV is the core specialization pass | Melançon/Feeley/Serrano ECOOP 2024 |
| D6 | Value representation: LLVM 23 byte type `b64` holding a Float-Self-Tagged (or NaN-boxed, benchmark both) JSValue; unboxed i32/f64/i8 wherever proven | 01 §1.5; Float Self-Tagging OOPSLA 2025 |
| D7 | Data-level adaptivity without JIT: V8-style elements kinds and per-field representations in shapes (int8/int32/double/any) with transitions | V8 maps, PyPy storage strategies |
| D8 | Memory: custom non-moving per-isolate heap. Escape analysis → stack/region; ownership + borrow inference + Perceus RC with reuse (non-atomic, per isolate); stop-the-isolate precise tracing first (also a correctness oracle); then bounded trial deletion; then concurrent SATB mark. Statically acyclic shapes never buffered. Mark at event-loop turn boundaries when cheap. | Fable + Codex; Perceus, Lean, Nim ORC, Bacon–Rajan |
| D9 | GC roots: marker address space (`u` non-integral flag), own Julia-style root-finding pass, shadow stack fallback; do **not** depend on statepoints | 01: statepoints in maintenance, EH relocation broken |
| D10 | Not MMTk/LXR as core (deferred counts break uniqueness/reuse); keep it as a benchmark | Fable + Codex |
| D11 | eval/new Function/import(): build-time resolution (constant folding, partial evaluation, glob manifests); else `EvalError` via HostEnsureCanCompileStrings; blocked `import()` rejects its promise. JIT mode compiles them via the embedded pipeline | user + Codex; ECMA-262 |
| D12 | Optional JIT = ORC ReOptimizeLayer + embedded MLIR bytecode + guard/range profiles; out-of-process capable; AOT code always remains valid | 01 §ORC |
| D13 | async/generators: switched-resume coroutines + `coro_elide_safe`/CoroAnnotationElide; Lua coroutines later need stackful switching | 01 §coroutines |
| D14 | Slow-path helpers use `preserve_mostcc`; ICs are data cells (shape id + slot), never code patching | 01; Hopc CC 2019/2020 |
| D15 | Startup: build-time execution of replay-safe module init, snapshotted into `.data`; env/I/O-dependent init runs normally | Native Image OOPSLA 2019; Codex |
| D16 | Native addons via Node-API; V8-internal addons out of scope | Codex |
| D17 | Target LLVM ≥ 23; MLIR Python (nanobind) bindings acceptable for prototyping, C++ for the real compiler | 01 |

## 3. Architecture

### 3.1 Pipeline

```
TS/JS source ──(TS 7 checker for hints, or SWC/oxc parse)──►
  js dialect        spec-level ops (abstract operations), AST-faithful
                    — evaluate Google JSIR as the base (RFC Apr 2026)
  ──► dyn dialect   shared by JS/Py/Lua/Ruby: !dyn.value, shapes, IC cells,
                    watchpoints, guards, envs/closures, coroutines, effects
  ──► typed dialect static BBV + summaries + TS hints: unboxed scalars,
                    fixed layouts, versioned regions with guards
  ──► own dialect   escape/region, borrow/move, dup/drop, reuse tokens
  ──► llvm dialect  b64 values, GC addrspace, root pass, coroutines,
                    preserve_most stubs ──► LLVM 23+ ──► ThinLTO/PGO/BOLT
```

### 3.2 Build model

Per package: MLIR bytecode + generic native code + summary (exports, call targets, effects, escape/ownership signatures, shapes, world effects). Semantic linker solves summaries by SCC, imports bodies under budget, requests specializations; content-addressed cache keyed on compiler/ABI/resolution inputs/consumed facts.

### 3.3 Runtime (written in the same pipeline where possible)

- Object model: shapes with per-field representation, elements kinds, data-cell ICs, dictionary-mode fallback (compiled).
- Builtins and Node stdlib: native runtime bitcode and compiler intrinsics over a native dispatcher and direct OS adapters (Buffer stores, fs/net/crypto bindings).
- Strings: UTF-16 semantics required; use rope + Latin-1/UTF-16 dual representation internally.

### 3.4 Assumption invalidation

Watchpoint cells per assumption ("`Array.prototype[Symbol.iterator]` unmodified"). Writers flip the cell; guards check it (hoistable). In JIT mode flipping also triggers re-specialization. This replaces "freeze builtins".

## 4. Conformance strategy

- test262 in CI from milestone 1; Node's own test suite from the stdlib milestone.
- Differential testing vs Node on every guard-exit path (re-entrant getters, proxies, prototype changes, lying `.d.ts`, array holes, NaN, -0).
- ESMeta/JEST for spec-derived test generation and as an oracle.
- Every optimization has an off-switch; RC-elision-disabled and specialization-disabled builds must give identical results.

## 5. Milestones

| M | Deliverable | Proves |
|---|---|---|
| M0 | Repo scaffold: MLIR out-of-tree project on LLVM 23, test262 runner, Node differential harness, benchmark harness (vs Node, Bun, Bun AOT, Perry, Porffor, scriptc, QuickJS) | infrastructure |
| M1 | Numbers/strings/objects/functions/closures subset: `dyn` dialect, b64 values, shapes + data ICs, entry-level versioning with compiled generic fallback, simple RC + stop-the-isolate tracer, shadow-stack roots | core thesis: speculation without interpreter |
| M2 | Static BBV + summaries across modules; elements kinds; watchpoints; ESM/CJS cycles; build-time eval/import resolution | closed-world power |
| M3 | Ownership dialect: escape/region, borrow inference, Perceus reuse; trial deletion; WeakRef/FinalizationRegistry/WeakMap | GC reduction |
| M4 | async/await, generators, Promise jobs, event loop; fs/net/Buffer streams; Node-API | real programs |
| M5 | Mid-function side exits (Deoptless-style); JIT tier via ReOptimizeLayer; PGO loop | peak performance |
| M6 | Build-time init snapshots; concurrent mark; worker_threads + SharedArrayBuffer | startup + scale |
| M7 | Product driver (docs/product.md): `--kind exe/staticlib/cdylib`, `--emit` stages, `-Xmlir/-Xllvm/-Xlinker`, `--target`/`-C` flags, linking (`-l`, static/dynamic, LTO, gc-sections) | tsllvm is a real toolchain |
| M8 | `node:ffi` compiled to direct C-ABI calls (static, dynamic and dlopen modes, callbacks as trampolines), plus C exports with generated headers | zero-overhead native interop with the same source running on Node |

## 6. Risks

- **Stdlib surface** (Node + ECMA-262 builtins) dominates effort; share native semantics between compile-time evaluation and runtime execution, and generate stubs from specs.
- **Code size** from versioning: clone budgets, PGO-selected versions, BBV cap of ~2 versions/block.
- **Compile time** of whole-program analysis: summaries only, parallel partitions, cache.
- **RC overhead** on mutation-heavy code: borrow inference, deferred decrements in loops, benchmark vs LXR.
- **Guard-exit correctness** (exception order, getter side effects): differential testing + specialization-off oracle.

## 7. Open research contributions (gaps found in 02)

1. Native AOT lowering of JS generators/async functions.
2. Ownership/RC inference for a dynamic OO language.
3. Full TypeScript to native with sound use of annotations without semantic change.
