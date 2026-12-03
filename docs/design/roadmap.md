# Roadmap

[GitHub milestones](https://github.com/Rajaniraiyn/tsllvm/milestones) track active work, with native sub-issues for deliverables and dependencies for prerequisites. Milestones use completion criteria without due dates. This document records design decisions, evidence and deferred options.

Plan as of main at `b1f87a31` (2026-12-02). The evidence is in the [research survey](../../research/05-survey.md). Status markers: **done** (merged, with PR), **partial**, or blank (open). Work alternates **feature sprints** with **consolidation passes**:

- **Feature sprint:**
  - one owner per area
  - at most one open stack of at most four PRs per owner
  - no stack waits behind another
- **Consolidation pass:**
  - merge or close every open PR, recording deferred work as issues
  - consolidate area by area, with measured PRs only
  - record the measurements in [measurements.md](../../research/measurements.md)

Every item keeps the [principles](../principles.md):
- observably identical to Node and ECMA-262
- native underneath
- one mechanism for many behaviors
- a compile error, never a silent divergence
- pay for use
- no new syntax

## Rules that apply to every item

1. **Dependencies enter as LLVM bitcode.**
   - C and C++ go through the bundled clang 23 (`-ffunction-sections -fno-exceptions -fno-rtti`).
   - Rust is `no_std` + `alloc` with `-Clinker-plugin-lto`, on a rustc whose LLVM major matches the project's. rustc 1.100 uses LLVM 23.1.5.
   - The allocator and panic handler route into the runtime, so Rust std never links opaquely.
   - LLVM then inlines across JS, C and Rust, internalizes, prunes, and later applies PGO to the whole program. Assembly kernels (BoringSSL perlasm) are allowed as leaf objects.
   - The opaque `libtsllvm_regexp.a` is the first violation to fix.
   - **Demand-linked dependencies stay visible to LTO.** A dependency that is linked only when used enters the same LTO module as bitcode and is gated by a link-feature bit, so the optimizer still inlines, internalizes and prunes across languages. No opaque archives, and no runtime CPU dispatch that hides reachability: pick the ISA at compile time, and use `target_clones` only on measured hot kernels. Every such dependency gets a symbol-absence check for programs that don't use it and a size gate for programs that do.
   - **Vendoring:**
     - External sources are git submodules under `third_party/<name>`, pinned to a tag or commit.
     - Local changes are `.patch` files under `third_party/patches/<name>/`, applied in the build directory so checkouts stay pristine. Prefer the library's own configuration macros or a wrapper translation unit over patching.
     - `third_party/README.md` lists every dependency with its pin and license.
2. **Use a mature implementation** where keeping our own buys little, and prefer the one Node uses wherever its bytes or errors are observable: Temporal through temporal_rs, URL through Ada, HTTP through llhttp.
   - **Own** a component where tsllvm's semantics, layouts or pruning give an edge: the GC, objects and shapes, ICs, strings, the RegExp engine, JSON, the dispatcher.
3. **Native per platform, not the lowest common denominator.** Follow [platform.md](platform.md): compile-time capability profiles and a native provider for each OS.
4. **Every change is measured** against the previous release and against Node: CPU, wall time, peak and post-GC RSS, startup, binary size, and syscall and fault counts.
5. **Resources use explicit resource management.**
   - Every native resource implements `Symbol.dispose` or `Symbol.asyncDispose`: file handles, sockets, child processes, workers, stream readers, locks, timers, FFI libraries, Wasm instances.
   - `using`, `await using`, `DisposableStack` and `AsyncDisposableStack` are the single lifetime mechanism.
   - The compiler treats a `using` scope as a visible end of lifetime, for deterministic release and region or stack placement.

## Phase 0: use what LLVM already does

Evidence: [survey §10](../../research/05-survey.md#10-what-llvm-and-mlir-already-do).

| # | Work | Status |
|---|---|---|
| 0.1 | `PipelineTuningOptions` as clang sets them (SLP on at O2+); FunctionSpecialization on literal constants and MergeFunctions on by default where measured | **partial**: SLP and vectorizer defaults (#629). MergeFunctions saved 0 bytes, so it stays off |
| 0.2 | Intrinsic ID drift guard: generate the Rust table through the clang preprocessor, plus `_Static_assert`s | **done** (#640) |
| 0.3 | Emit the heap root table after optimization so GlobalOpt folds module slots | |
| 0.4 | Attributed opaque allocation calls (`allockind`, `allocsize`, `alloc-family`) plus a port of Julia's AllocOpt; inline the bump allocator late | |
| 0.5 | LLVM facts from DynToLLVM: TBAA for JS slots and shapes, `!invariant.group` on shape loads, `!range` on tags, `noundef`, and `cold`/`!prof` on guard and IC-miss edges, validated with Alive2 | |
| 0.6 | LTO pre-link and post-link pipelines, ThinLTO in place of `RuntimeImport.cpp`, a shipped runtime PGO profile | [Keep the current default and precompiled importer](../../research/measurements.md#deployment-unit-llvm-pipelines). Revisit ThinLTO with reusable package partitions and PGO with a separate training corpus |
| 0.8 | Exact-semantics intrinsic lowerings ([survey §15](../../research/05-survey.md#15-js-operations-mapped-onto-llvm-intrinsics-with-exact-semantics)): Math.max/min/round/sign/fround/imul/clz32, ToInt32 fast path, clamped stores, DataView bswap, typed-array fill/indexOf, String indexOf first-unit scan, `smul.with.overflow`; each with a Node difftest corner-case list | **partial**: all but `smul.with.overflow` (#652, #653, #654) |
| 0.9 | Baseline CPU decision (x86-64-v2 or inline SSE2 rounding) so floor/ceil/trunc inline; Rust-style function attributes; cold `!prof` on exception checks; MergeFunctions + machine outliner at `-Oz`; stripped or compressed DWARF by default | **done** (#662, #663, #665) |
| 0.7 | MLIR `CallOpInterface`, `DialectInlinerInterface` and `Destructurable*` on `dyn`, then add inline, sccp and symbol-dce | |

## Giving LLVM every fact we have

Evidence: [survey §19](../../research/05-survey.md#19-giving-llvm-every-fact-we-have). Every fact must be provable or guard-dominated, and checked by the trap mode.

| # | Work | Status |
|---|---|---|
| F.1 | `-C llvm-facts=check`: lower representable facts to trap-on-violation checks; CI difftest crossed with hint modes and encodings | Decoded String nonnull and alignment checks with focused CI coverage |
| F.2 | `branch_weights` (1:2000) and `cold` on exception, safepoint and IC-miss edges | **done** (#663, #666) |
| F.3 | Runtime C attributes: `cold noinline preserve_most` thunks for IC misses, the allocation slow path and heap poll; `returns_nonnull`/`assume_aligned` on the allocator; `pure`/`const` on proven helpers | **partial**: `preserve_most` cold thunks (#668) |
| F.4 | HotColdSplitting through PassBuilder | **done**, opt-in (#670) |
| F.5 | `noundef` everywhere; `range` on i32/i1/tags; `nonnull`/`dereferenceable`/`align` on decoded pointers | **partial**: ABI attributes (#663) |
| F.6 | A `tsllvm.llvm` translation interface for load metadata, `!callees`, `!unpredictable`, `allockind` and value-profile `!prof` | |
| F.7 | TBAA storage families for slots, shape words, elements, cells, frames and headers | |
| F.8 | `memory(...)`/`nounwind`/`willreturn` from effect summaries and manifest purity | |
| F.9 | LLVM `switch` lowering for int32 switches, generator state and atom dispatch, so DFA jump threading applies | **partial**: int32 switch (#672) |
| F.10 | `!invariant.load` on permanently read-only data | |
| F.11 | The LTO pipeline for the linked unit; MergeFunctions through PTO; IPRA | |
| F.12 | IRCE with cleanup for typed and dense array bounds | |
| F.13 | Guarded direct calls from closed-world callees, then `!callees` | |
| F.14 | Loop metadata and `separate_storage`/scoped noalias for proven-distinct views | |
| F.15 | Research spike: widenable guards plus `deoptimize` lowered to a `musttail` call into the compiled generic continuation | |

## Internal metaprogramming and build-time evaluation

Evidence: [survey §11–13](../../research/05-survey.md#11-compile-time-evaluation-no-new-syntax). Everything here is internal: no new syntax, behavior or API.

| # | Work | Status |
|---|---|---|
| M.1 | A policy manifest on the existing link-feature selector. Per-site allocation attributes, per-instance strategy contexts in the runtime, a `-v` decision report, and a CI matrix that forces every value | Decimal parsing pilots TableGen policy choices, site demand reporting and forced providers |
| M.2 | Generate runtime-call lowering from ODS or a shared manifest, and generate Node argument validation from a per-API manifest | Runtime call declarations and lowering generated from `RuntimeAbi.td` (#850) |
| M.3 | String, element and typed-array kernel variants by including one kernel twice (prerequisite for 1.10) | |
| M.4 | A CacheIR-style IC `.def` generating guards, the miss recorder, lowering and later stencils (with 1.3) | |
| M.5 | PDLL `dyn` rewrite rules with SMT or Alive2 checks; a test matrix generated from the manifests; ESMeta as a second oracle | |
| M.6 | A build-time evaluator: purity facts in the manifest, binding-time analysis over module init, a sandboxed ORC build isolate, and a heap image in `.rodata`/`.data` (D15) | |

The `--module-image` pilot tests the immutable part of M.6 with ASCII string
constants. It folds concatenation across acyclic static ESM dependencies using
the resolved local binding IDs. A module qualifies only when its body consists
of imports, local export lists and plain `const` declarations whose
initializers are already-known strings, literals or string concatenations.
Calls, property reads, mutable bindings, cycles, host modules and suspension
keep the affected module and its dependents on their normal evaluation path.
The evaluator bounds input size, nesting and total image size. This pilot
uses a frontend expression fold in place of the general ORC evaluator.

LLVM emits UTF-16 units in constant storage and a static runtime string
header with a loader relocation for the units pointer. The normal module
evaluation body publishes the boxed string at the original binding store,
preserving loader order and temporal dead zones. The image holds no managed
heap edges. Each build proves eligibility again. A reusable summary would
need to fingerprint the resolved imports and their purity and value proofs,
plus the compiler, target and runtime ABI, before skipping that analysis.
| M.7 | WebIDL-generated bindings for the Phase 2 Web APIs | |

## Memory model direction

[memory.md](memory.md) designs static-first memory management: compile-time placement and deterministic release points, with a cycle reclaimer linked only when a proof fails. It starts with a heap census and a reporting-only classifier, and has kill criteria that fall back to item 1.1 below.

[Survey §14](../../research/05-survey.md#14-layered-memory-management-instead-of-a-traditional-gc) layers memory management so that most objects never reach a collector:

1. **L0, compile-time placement:** sinking, stack, regions, immortal heap image.
2. **L1, ownership RC with reuse.**
3. **L2, a cycle-only backstop.**
4. **L3, the existing mark-sweep** as a cold emergency path.

**Gate for L1:** build a heap census first. Add RC only if most bytes sit in shapes that can't form cycles. Phase 1 items 1.1, 1.4 and 1.7–1.9 are the L0 groundwork.

## Easy and mid wins from other projects and languages

Evidence: [survey §16–18](../../research/05-survey.md#16-lessons-from-perry-scriptc-j8-and-bun).

| # | Work | Effort | Status |
|---|---|---|---|
| W.1 | SIMD/Horspool string search for indexOf, includes and lastIndexOf | Easy | **done** (#654) |
| W.2 | `cold`/`!prof` on guard, IC-miss and exception edges; `noinline` entry calls; `minsize` for cold and startup code; rodata NaN-box constants | Easy | **done** (#663, #666, #668, #665) |
| W.3 | Integer fast path before Ryu; Clinger fast path before the full parser; jeaiii itoa | Easy | **partial**: integer fast path (#656), Clinger (#676) |
| W.4 | Swiss-table index over dense entries for Map and Set; rapidhash cached in string headers | Easy | |
| W.5 | Prefetching mark worklist; immortal one-unit and small-integer strings | Easy | **partial**: mark prefetch (#659) |
| W.6 | `fs.copyFile` clone/copy_file_range/sendfile chain; fstat-sized `readFile` | Easy | **partial**: fstat-sized `readFile` (#657) |
| W.7 | SIMD typed-array sort; driftsort for comparator-less primitive arrays | Easy | |
| W.8 | Object guard groups; fact-list guard elimination and guard LICM | Mid | |
| W.9 | I32/F64/Boxed representation lattice with backward int demand; int64 loops with an exact double shadow | Mid | |
| W.10 | Whole-program may-throw; frame records dropped when `.stack` is unread | Mid | |
| W.11 | Append-in-place string buffers; string cursor loops; destination-passing for spreads, concatenation and templates | Mid | |
| W.12 | JSON shape caches and stringify templates; simdjson-style indexing | Mid | |
| W.13 | Prelinked module graph; profile-ordered text and rodata; runtime-free tiny programs | Mid | |
| W.14 | Higher-order function cloning per inline closure; by-value captures; Map get/set fusion | Mid | |
| W.15 | Trusted-hint tiers T1–T5 with the new lie modes, under [principle 6](../principles.md#6-typescript-is-never-slower-than-its-javascript) (on ≥ stripped; lying ≈ stripped; CI-gated) ([survey §17](../../research/05-survey.md#17-trusting-typescript-hints-more-and-automatic-parallelism)) | Mid–Hard | |
| W.16 | Automatic parallelism P1–P3 | Mid–Hard | |
| W.17 | Inferred regions with a strategy per region, CTRC, SCC counting for frozen graphs, sticky-mark young collection ([survey §18](../../research/05-survey.md#18-experimental-languages-memory-and-data-structures)) | Hard | |
| W.18 | From [survey §20](../../research/05-survey.md#20-abandoned-proposals-we-can-do-better): identity-free flattening plus in-place construction; macrotask regions; borrowed-parameter summaries; per-function error ABI; compiler-inserted frees; per-task temporary allocator | Mid–Hard | |
| W.19 | From survey §20: inferred SoA; composite keys and hash-consing of frozen graphs; relative-pointer heap image; TI-style definite properties and static elements kinds | Mid | |

## Phase 1: throughput and memory (the measured gaps)

Long object-heavy programs lose to Node by 5–14×, and garbage allocated inside functions is never collected (§1 of the survey).

| # | Work | Target |
|---|---|---|
| 1.1 | **General GC coverage.** Safepoints in allocating functions and loops, between awaits, and in generator resumes. Conservative native stack scan (x86-64/AArch64) plus typed roots. An interval that grows with the heap (live × 2, at least 8 MB) | The 1 GB probe at about Node's 60 MB; Splay and DeltaBlue RSS at or below Node |
| 1.2 | **Atoms:** compile-time key IDs for literal keys, a weak runtime intern table for dynamic keys, pointer-equal key compare, key→slot hash for shapes | `own_index`/`memcmp` gone from profiles |
| 1.3 | **Polymorphic and megamorphic, prototype-aware ICs, inlined into generated code.** Up to 4 ways, validated by prototype-shape watchpoint epochs. A global (shape, key) megamorphic cache. Watchpoints on user class prototypes for devirtualization | Richards and DeltaBlue within 1.5× of Node |
| 1.4 | **Precomputed shapes for constructors, class fields and literals:** one allocation with the final shape and direct slot stores. Partial escape analysis and allocation sinking. Inline allocation fast path and allocation folding | class-layout ≤ 10 ms |
| 1.5 | **Number↔string conversion** with Ryu or Dragonbox and fast_float | mixed-arithmetic beats Node — **done**: Ryu (#630, #645), integer fast path (#656), fast_float (#676); 16.4 ms against Node's 45.3 ms |
| 1.6 | **Integer-key fast path** before property-key stringification. Unboxed arithmetic on loads, guarded by the field representation (`FIELD_F64`/`FIELD_I32`). Complete the elements-kind lattice | n-body within 1.5× of Node |
| 1.7 | **Smaller objects:** dictionary, watchpoint, private and wrapped fields move to side tables, for about 48 B per object. Butterfly storage | About 2× less heap |
| 1.8 | **Page layer `tspal`:**<ul><li>Linux `mmap`/`madvise`, macOS `mach_vm` plus `MADV_FREE_REUSABLE`, Windows `VirtualAlloc2` plus `DECOMMIT`, and a freestanding arena</li><li>An aligned chunk cage, so a pointer finds its page in O(1)</li><li>A purge policy that takes empty pages through dirty, then lazy free, then decommit</li><li>Geometric size classes to 8 KB with direct large spans</li><li>ArrayBuffers on reserved, zero-filled pages that grow in place</li><li>Stopgap first: `malloc_trim` after a GC that freed pages</li></ul> | Post-GC RSS ≈ live bytes + 10% — **partial**: `malloc_trim` stopgap (#636), adaptive GC interval (#641) |
| 1.9 | **Leak proof:**<ul><li>Native resources have layouts with sweep hooks</li><li>No permanent roots</li><li>Caches are bounded or weak</li><li>All native bytes are charged to the GC</li></ul>CI gets ASan/LSan, RSS-bound (1× against 10×) and fd-count jobs | Leaks fail CI |
| 1.10 | **One-byte strings, ropes, slices**, simdutf transcoding, and cached seeded string hashes | About half the string RSS; string-concat allocation collapses |
| 1.11 | **Size:**<ul><li>Strip or split DWARF by default</li><li>Stop linking Rust std backtrace and gimli and the RegExp matcher when no RegExp is reachable</li><li>Ship the Intl provider in release packages, so `Date` arithmetic builds from the tarball</li></ul> | Typical binary < 1 MB — **partial**: ICU in release packages (#631, #647, #660), `-Oz` folding and DWARF strip (#665) |

## Phase 2: real projects

The [big-project probe](../../research/05-survey.md#9-large-real-projects) found that with the packaged release build, 2 of 18 well-known projects build and match Node (semver and json5). Five more pass with the Intl provider or small shims. Unblock in order of projects unblocked.

0. **Correctness and coverage first:**
   - **Ship the Intl provider** (1.11).
   - **No silent run-time failures.** `new Function` over non-constant source and missing built-in members (`Buffer.allocUnsafe`) fail at run time today. They must be compile errors naming the construct until they are implemented.
   - **No diagnostics in dead or `typeof`-guarded code.**
   - **A dynamic slow path for observable global lookups** (`global.x`, `globalThis[k]`, `Function('return this')()`, non-literal `require`). Today these turn Intl, JSON and console calls into errors across the whole program.
   - **A general runtime `console.log`, `console.dir` and `util.inspect` path**, including Error formatting with a stack string.
   - **Front-end scalability**, since about 0.5 MB of input takes 4–10 minutes and GBs of memory. Profile on @babel/parser (one 508 KB file) and the TypeScript compiler (6.2 MB), and fix them before anything else in this phase.
1. **Load-time globals:**
   - URL (Ada), TextEncoder and TextDecoder (simdutf), atob/btoa
   - EventTarget, Event, CustomEvent, DOMException
   - AbortController and AbortSignal (`timeout`, `any`)
   - `performance`, `crypto.getRandomValues`, `crypto.randomUUID`
   - single-isolate structuredClone, `navigator`
   - createHash and HMAC (BoringSSL)
   - small Node modules: `tty` (isatty), `perf_hooks`, `assert`, and the remaining Buffer members
2. **I/O substrate:**
   - one epoll/io_uring (IOCP, kqueue) wait for timers, workers and I/O
   - nonblocking stdout and stderr with `drain`, and Node's exit-time behavior
   - a separate DNS lane
3. **Streams and processes:**
   - node:stream core, with WHATWG streams on the same core
   - process.stdin, readline, fs streams
   - child_process (posix_spawn plus pidfd, CreateProcessW)
   - The node:stream ordering policy (port Node's ordering against its source, or compile its MIT stream sources) is a decision to record before starting.
4. **Network:**
   - net, dns, tls, http and https on llhttp
   - fetch, Headers, Request, Response, Blob, File, FormData
   - native body fusion: `Response.text()` without a JS stream, and splice or sendfile when piping
5. **Compression and crypto:**
   - zlib (Node's deflate) and the Compression streams, brotli, zstd
   - the rest of node:crypto, crypto.subtle
6. **Workers:**
   - isolate extraction: the dispatcher, timers, realm and dynamic shapes move into a TLS isolate record
   - worker_threads and Web Worker on one core, MessageChannel, BroadcastChannel
   - zero-copy transfer
   - SharedArrayBuffer with reserved maximum length
   - Atomics (#515) on LLVM atomics, `wait` via futex, WaitOnAddress or ulock
   - parallel GC marking
7. **Then:** WebSocket, http2, URLPattern.

## Phase 3: language and module completeness

| Area | Work |
|---|---|
| Temporal | temporal_rs through `temporal_capi` as bitcode, gated by demand for each type. Time zones from the pinned Node ICU `zoneinfo64.res`, shared with Date and Intl. Unblocks 13,466 Test262 variants |
| Intl | Keep ICU4C static as the default for byte parity with Node. Add an opt-in ICU4X small-binary profile for NumberFormat, PluralRules, Collator, Segmenter and ListFormat, gated per locale and service by the difftest. Finish #476 |
| Modules | Import attributes and JSON modules, `import defer`, source-phase imports, `import.meta.resolve/dirname/filename`, `export * as ns`, dynamic `import()` without an on-disk entry. All resolved at compile time where possible |
| Recent built-ins | Iterator helpers, Set methods, `Array.fromAsync`, `Promise.withResolvers`/`try`, `RegExp.escape`, `Float16Array`, `Math.sumPrecise`, `Atomics.pause`, standard decorators and `accessor`. Later: ShadowRealm, AsyncContext |
| Errors | JS-visible `Error.stack` and CallSite (#513), using the merged logical-stack records |
| TypeScript | Enums, namespaces, decorator metadata, `satisfies`, const type parameters; align with `erasableSyntaxOnly` and `isolatedDeclarations`. Types stay hints |
| Open issues | #186, #146, #143 (design drift). Closed: #622, #618, #538 (#632, #633, #634) |

## Phase 4: RegExp and dynamic code

- Select a RegExp strategy per pattern at compile time:
  - SIMD UTF-16 literal search
  - a required-literal prefilter
  - automatic removal of backtracking that can't be observed
  - a compile-time DFA via `regex-automata`, used inside the compiler only
  - a lazy DFA before the backtracker, with a linear-time fallback
- The RegExp archive becomes bitcode.
- Runtime `new Function` and unbounded eval block 5 of 18 large projects (uglify-js, ajv, handlebars, ejs, `_.template`).
- A copy-and-patch baseline compiles runtime source (unbounded eval, `new Function`, dynamic RegExp) without shipping LLVM. ORC stays the optional optimizing tier, fed by CacheIR-style IC records.

## Phase 5: platforms and toolchain

- **[platform.md](platform.md) phases:** Windows x64, then Windows ARM64, static musl, freestanding.
- **Toolchain:** ThinLTO and distributed ThinLTO for program + runtime + deps, two-stage PGO plus a shipped corpus profile for the runtime, CSSPGO/AutoFDO, `target_clones` multiversioning (baseline x86-64-v2), loop and SLP vectorization (with bounds-check versioning and `noalias`), BOLT/Propeller for large binaries, and a compile-time heap image with static roots (D15) for startup.
- **Wasm hosting:**
  - Wasm modules known at build time compile ahead of time to bitcode with `wasm2c` or WAMR's LLVM AOT, then LTO with the JS.
  - Dynamic modules embed WAMR or Wasmtime (`no_std`), linked only when reachable.
  - `node:wasi` maps onto the platform contract.
  - Component bindings are generated from WIT at compile time.

## Phase 6: systems profiles

- Add `alloc` (hosted, arena, regions, none), `throw` (unwind, abort) and `isr` policies to the platform profiles, resolved through link demand. Each violation is a compile error that shows the proof chain.
- A `tsllvm:sys` intrinsic module:
  - mapped raw ArrayBuffers
  - volatile and MMIO access, fences, `asm`
  - TS interfaces as struct layouts over a DataView
- Targets in order:
  1. thumbv7em/RISC-V on QEMU, with llvm-libc baremetal and compiler-rt
  2. Wasm32 with shadow-stack roots, exnref and WASI 0.3 component exports
  3. eBPF and emitc for allocation-free, loop-bounded code
- Embedded ORC plugins with per-isolate heaps.

## Revivals of rejected decisions

Evidence: [survey §21](../../research/05-survey.md#21-revisiting-rejected-decisions-as-hybrids). Every rejection records its blocking condition and the trigger that would revive it.

| # | Revival | Status |
|---|---|---|
| R.1 | fast_float split: Clinger inline, Eisel–Lemire demand-linked | **done** (#676) |
| R.2 | Atomics completed for a single isolate (#515) | **done** (#677): +520 Test262 variants; the other 258 need multiple agents (224), immutable ArrayBuffers (18) or differ from pinned Node (16) |
| R.3 | Error.stack linked only when `.stack` is reachable (#513) | |
| R.4 | atob/btoa and TextEncoder/TextDecoder on demand-linked simdutf | **partial**: UTF-8 TextEncoder (#678) and streaming TextDecoder (#680) on simdutf bitcode. `atob`/`btoa` wait on #513, because their `DOMException` must inspect like Node's |
| R.5 | ICU4X per service and locale when proven byte-identical | |
| R.6 | Automatic value-encoding choice | |
| R.7 | Swiss-table index above a size threshold | |
| R.8 | `preserve_none` through the F.6 hook | |
| R.9 | Outliner and HotColdSplitting driven by weights, then PGO | |
| R.10 | Widenable guards limited to preheader-entry continuations | |
| R.11 | AArch64 MTE/TBI check mode for static frees | |
| R.12 | Copy-and-patch stencils from runtime bitcode | |

## Deferred

Attempted or measured, then set aside, with what blocks each:

- **0.3 late root table:** GC reads module slots, and LLVM has to see those reads. Emitting the table after optimization would hide them from alias and liveness analysis.
- **MergeFunctions by default:** it saved 0 bytes in #665.
- **F.1 fact-check mode:** checking poison, undefined values and invariant-load lifetimes needs more instrumentation than one small change.
- **W.4 Swiss-table Map and Set:** the storage migration touches live iterators, weak tracing, timer indexes and string layout. R.7 keeps the narrower threshold version.
- **`fs.copyFile` chain (W.6):** a new Node API with exact errors and partial-copy cleanup.
- **Immortal short strings (W.5):** waits on the string layout (1.10) and executable size.
- **Checked int32 multiply (0.8):** not started.
- **`atob` and `btoa` (R.4):** their `DOMException` needs JS-visible `Error.stack` (#513) to print like Node.
- **`TZ` caching:** superseded by #413.

## Not planned

- **GPU, WebGPU and [Shokado](https://shokado.org/):** Node core has no `navigator.gpu` and no roadmap item for one, and WinterTC leaves it out. The feasibility notes are kept in §8 of the survey. Revisit if Node or WinterTC adds WebGPU.
- **OS ICU as the default Intl provider:** it can't match Node's output on any OS.
- **mimalloc wholesale, LLVM GC statepoints, Wasm GC through LLVM, our own libc, an AssemblyScript-style subset, new syntax.**
