# Research survey (2026-12)

Research done against main at `a370d447` and a packaged release build of it. It covers seven threads, plus a measurement of large real projects. The plan built from it is in [the roadmap](../docs/design/roadmap.md). Claims cite sources. Measurements name the binary and the method. Nothing in this survey changed code.

## 1. Measured state of the release binary

Method: the packaged x86-64 Linux release build of `a370d447`, against Node 26.12 on the same machine. Median of 5 runs, using a fork+`wait4` harness for wall time, user+sys time and peak RSS, and a 1 kHz ptrace PC sampler. Every output matched Node byte for byte.

| Workload | Wall ms (tsllvm / Node) | Peak RSS MB (tsllvm / Node) |
|---|---|---|
| hello world (startup) | **0.71** / 24.6 | **1.9** / 51.8 |
| fib, collatz, float-loop, bigint, hot-closure, string-builder, json, hot-array | 1.3–40 / 27–71 (wins 1.8–22×) | 1.8–16 / 54–57 |
| class-layout | 63.9 / **35.7** | 28.6 / 57.6 |
| mixed-arithmetic | 41.3 / **37.3** | 2.1 / 57.2 |
| Richards ×100 | 450 / **41** | 24.9 / 59.9 |
| DeltaBlue ×100 | 759 / **52** | **142.8** / 71.0 |
| Splay (real) | 457 / **96** | **307** / 142 |
| n-body ×20 | 294 / **37** | 4.0 / 59.0 |
| 3M small objects allocated inside a function | 539 / 33 | **1,040** / 60 (no GC ran) |

tsllvm wins on startup and baseline memory. It loses 5–14× on long object-heavy programs and uses more memory where garbage is never collected.

Profiled causes, in order:

1. **GC coverage.**
   - Collection runs only at host turn boundaries and at allocating loops in the generated entry ([gc.md](../docs/gc.md)).
   - Allocation inside ordinary functions or between awaits never collects. The root table is emitted only when the program reaches a poll point.
   - The 2 MB minimum interval collects too often where GC does run.
2. **Property lookup: 45–75% of samples on OO code.**
   - `own_index` (`runtime/objects/tsllvm_objects.c`) does a linear scan with `str_eq`. Keys are not interned, so it falls back to `memcmp`.
   - The inline cache handles one shape and only own data slots. It sits behind out-of-line calls, and prototype hits are never cached.
3. **Construction.**
   - Every field initializer goes through generic `define`, with a lookup plus a transition search. That makes construction O(n²) per object.
   - Object literals and generator result objects do the same.
4. **Number↔string conversion through libc.**
   - `strtod` accounts for 56% of mixed-arithmetic.
   - `shortest_decimal` (`runtime/tsllvm_rt.c`) loops up to 17 `snprintf("%.*e")` calls with `strtod` round-trips.
5. **Boxed arithmetic on property loads**: n-body spends 17% in `tsllvm_rt_binary_*`.
6. **Object size**: about 128 bytes for an empty object, against 24–40 bytes in V8.
7. **Size**:
   - Typical binaries are 3.3–3.9 MB, of which about 1.6 MB is DWARF.
   - Rust std backtrace and gimli code and the Rust RegExp matcher are linked even without any RegExp.
   - The release package omits the Intl provider, so `new Date() - start` fails to build (TSL2004) from the tarball, though it passes in CI.

## 2. Hand-rolled components versus mature alternatives

The runtime is 67K lines across 262 files. About 17K of those lines are generated tables or vendored code.

| Decision | Component | Alternative | Why |
|---|---|---|---|
| Replace | Number→string `shortest_decimal` | [Ryu](https://github.com/ulfjack/ryu), [Dragonbox](https://github.com/jk-jeon/dragonbox), [zmij](https://github.com/vitaut/zmij) | 20–100× faster. The shortest round-trip output is unique, so behavior is unchanged. |
| Replace | String→number `convert_decimal` (copies, then calls glibc `strtod`) | [fast_float](https://github.com/fastfloat/fast_float) (parses `char16_t`) | About 4× faster with no copy |
| Restructure | UTF-16-only strings | One-byte (Latin-1) strings plus [simdutf](https://github.com/simdutf/simdutf), which Node and Bun use | About half the RSS for ASCII text, plus SIMD I/O and base64 |
| Replace | Unseeded, uncached FNV-1a string hash | Hash cached in the string header, using [rapidhash](https://github.com/Nicoshev/rapidhash) or wyhash seeded by `getrandom` | Speed and HashDoS resistance |
| Replace | GC pages from glibc `malloc` | The native page layer in §7 | RSS returns to the OS |
| Compress | Unicode and RegExp case tables (about 6.4K lines) | Two-stage tries shared between String and RegExp | 70–80% smaller tables |
| Keep | fdlibm, merge sort, Karatsuba BigInt, JSON (UTF-16 input), the GC, the RegExp engine | — | Exact V8 behavior, bitcode pruning, or a layout only tsllvm has |
| Defer (no gain) | Annex B and legacy features (under 600 lines in total) | — | Each one is already a separately pruned intrinsic |

## 3. Intl, Temporal and time zones

**Probes:** rustc 1.100.1, opt-level `s`, LTO, stripped. Sizes are measured against a 284 KB Rust std baseline.

**OS ICU:** not viable for matching Node.
- Windows `icu.dll` versions change with each OS build ([MS docs](https://learn.microsoft.com/en-us/windows/win32/intl/international-components-for-unicode--icu-)).
- macOS `libicucore` is private API.
- Linux distro libicu is versioned per release.
- Node, Chromium and Deno all bundle their own ICU.
- The OS ICU could only ever be an opt-in "host locale" profile.

**ICU4X 2.x:**
- Much smaller than ICU4C:
  - decimal formatting for every locale: +54 KB
  - DateTimeFormat for all locales: +1.1 MB, against 2.5 and 4.2 MB for the ICU4C en-US probes
- It is not byte-identical with Node. Date formatting differs in `ru`, `ko` and `sr-Latn`, and DisplayNames, RelativeTime, Duration and units are still experimental ([data management](https://github.com/unicode-org/icu4x/blob/main/tutorials/data-management.md)).

**temporal_rs** ([boa-dev/temporal](https://github.com/boa-dev/temporal)):
- V8 uses it to ship Temporal, and it passes about 99% of Test262 ([Intent to Ship](https://groups.google.com/a/chromium.org/g/blink-dev/c/s58GKzoQZFg)).
- It supports `no_std` and has a C FFI (`temporal_capi`).
- PlainDate costs +24 KB. ZonedDateTime with an embedded tzdb costs +384 KB.

**Time-zone data:** use `ZoneInfo64TzdbProvider` over the pinned Node ICU `zoneinfo64.res`, so Date, Intl and Temporal share one source.

**Rust and LTO:** rustc 1.100.1 is built on LLVM 23.1.5, and the project uses LLVM 23. Rust crates can therefore join cross-language LTO with `-Clinker-plugin-lto` ([rustc docs](https://doc.rust-lang.org/rustc/linker-plugin-lto.html)). Build them `no_std` + `alloc` so Rust std never links in opaquely.

## 4. Engine techniques to adopt

Mapping key: (a) ahead-of-time proof, (b) guarded fast path plus compiled generic path, (c) ORC tier.

| Technique | Source | Map |
|---|---|---|
| One-byte strings, ropes, slices and thin strings | V8 `string.h`; JSC 8-bit strings and `JSRopeString` | a+b |
| Heap image built at compile time with static roots (D15) | [V8 static roots](https://v8.dev/blog/static-roots); Graal image heap | a |
| CacheIR: IC stubs stored as data, then transpiled for PGO and the JIT | [SpiderMonkey CacheIR](https://searchfox.org/mozilla-central/source/js/src/jit/CacheIR.cpp), [Warp](https://hacks.mozilla.org/2020/11/warp-improved-js-performance-in-firefox-83/) | b+c |
| Polymorphic and megamorphic, prototype-aware inline caches, inlined into generated code | V8 stub cache; JSC | b |
| Atoms (interned u32 keys) | QuickJS `JSAtom`; V8 internalized strings | a+b |
| Partial escape analysis and allocation sinking | [Stadler et al., CGO 2014](https://dl.acm.org/doi/10.1145/2581122.2544157); [LuaJIT](http://wiki.luajit.org/Allocation-Sinking-Optimization) | a+b |
| Inline allocation fast path and allocation folding | V8 Turboshaft; JSC FTL | a |
| Sticky-mark-bit generational GC on a non-moving heap | [JSC Riptide](https://webkit.org/blog/7122/introducing-riptide-webkits-retreating-wavefront-concurrent-garbage-collector/) | a |
| Watchpoints on user prototypes and structures | [JSC speculation](https://webkit.org/blog/10308/speculation-in-javascriptcore/); V8 constant fields | a+b |
| Complete elements-kind lattice | [V8 elements kinds](https://v8.dev/blog/elements-kinds) | a+b |
| Span marking and vectorized scanning | [Go Green Tea GC](https://go.dev/blog/greenteagc) | a |
| Static profile prediction and a PGO loop | [GraalNN](https://2025.cgo.org/details/cgo-2025-papers/45/GraalNN-Context-Sensitive-Static-Profiling-with-Graph-Neural-Networks) | a |
| Copy-and-patch baseline for runtime-compiled source | CPython JIT; [Sparkplug](https://v8.dev/blog/sparkplug) | c |
| Typed fast entries for host and FFI calls | V8 Fast API; Deno `op2(fast)` | b |

**RegExp:** keep our own engine, since ECMAScript's UTF-16, priority, capture-reset and lookbehind semantics rule out RE2, Hyperscan and PCRE2. Choose a strategy per pattern at compile time:
1. Literal patterns become a SIMD UTF-16 search.
2. Every pattern gets a required-literal prefilter.
3. Backtracking that can't be observed is removed automatically ([.NET](https://devblogs.microsoft.com/dotnet/regular-expression-improvements-in-dotnet-7/)).
4. Regular patterns get a compile-time DFA, built with `regex-automata` inside the compiler only.
5. Dynamic patterns get a lazy DFA in front of the backtracker, with a linear-time fallback ([PLDI 2024](https://arxiv.org/abs/2311.17620)).

## 5. Web APIs, workers and concurrency

**Inventory:** every name below sits in `is_host_global` (`crates/tsllvm-frontend/src/codegen.rs`) and is a compile error today.
- **Present:** timers, microtasks, EventEmitter, Buffer, URLSearchParams, util (partial), fs (partial).
- **Missing:**
  - URL, TextEncoder/TextDecoder, atob/btoa
  - EventTarget, AbortController, structuredClone, performance, Web Crypto
  - streams (WHATWG and node:stream), fetch/net/http/tls/dns
  - child_process, process.stdin, readline, zlib
  - worker_threads, MessageChannel, Atomics

**Dependencies:** use Node's own where bytes or errors are observable.
- [Ada](https://github.com/ada-url/ada) (URL)
- simdutf
- [llhttp](https://github.com/nodejs/llhttp)
- nghttp2
- BoringSSL (prunes under LTO; its assembly kernels stay leaf objects)
- Node's zlib fork for deflate (compressed bytes are observable), with libdeflate for inflate
- brotli and zstd
- `getaddrinfo` on the blocking pool

Streams run natively on the dispatcher. pipeTo between native endpoints can fuse into splice or sendfile.

**Concurrency:**
- **Isolate per worker.** Move the process-global dispatcher, timers, realm and dynamic shapes into one isolate record read through TLS. One worker is one OS thread and one isolate.
- **postMessage** uses one structured-serialize implementation and a per-port MPSC queue. ArrayBuffer transfer is zero-copy.
- **SharedArrayBuffer** backing stores reserve their maximum length (today `realloc` moves the bytes). Atomics lower to LLVM `seq_cst`. Possibly shared plain accesses are `unordered`.
- **Threads JS can't observe:** blocking I/O, async crypto and zlib, parallel GC marking and sweeping, compiler passes, and proven-pure typed-array loops above a size threshold.
- **Never parallelized:** FP reductions, multi-threaded compression output, and callbacks that may throw or use Math.random.

**Blocking today:**
- stdout and stderr to pipes loop on a blocking `write()`, with no `drain`.
- One 4-thread pool serves both fs and future DNS.
- Timers and workers wait separately.

## 6. JS/TS as a systems language (no new syntax)

The prior art points to profiles, not a dialect:
- **Embedded Swift:** subsets by what the closed world can prove ([vision](https://github.com/swiftlang/swift-evolution/blob/main/visions/embedded-swift.md)).
- **TinyGo:** `-gc=none` makes an allocation a link error.
- **Moddable XS:** about 99% of Test262 on microcontrollers by preparing at compile time.
- **GraalVM isolates** with C entry points.
- **Kotlin/Native and Nim:** both rule out RC as the base memory model.

**Profile policies** (resolved via link demand; each violation is a compile error naming the construct):
- `alloc`: hosted GC, bounded arena, regions, or `none`
- `throw`: `unwind` or `abort-on-uncaught`
- `isr`: no allocation, safepoint, throw or reentry

**`tsllvm:sys` intrinsic module:**
- `map` (unowned ArrayBuffer over a raw range), volatile loads and stores, `fence` and `asm`, all lowered to LLVM primitives
- TS interfaces as struct layouts over a DataView

**Wasm32:**
- linear memory with our own GC and shadow-stack roots (LLVM has no Wasm GC types)
- exnref or completion lowering
- WASI 0.3 component exports ([wasi.dev](https://wasi.dev/releases/wasi-p3))

**Reuse:**
- llvm-libc baremetal
- compiler-rt
- ThinLTO
- PGO/AutoFDO
- BOLT
- MLIR `vector`, `affine` and `emitc`

**Rejected:**
- an AssemblyScript-style subset
- LLVM GC statepoints
- Wasm GC through LLVM
- our own libc

## 7. Memory

**Page layer** (`tspal`, after [snmalloc's PAL](https://github.com/microsoft/snmalloc) and [mimalloc's prim](https://github.com/microsoft/mimalloc/tree/main/src/prim)):

| OS | Reserve and commit | Purge |
|---|---|---|
| Linux | aligned `mmap(PROT_NONE, MAP_NORESERVE)` cage | `MADV_FREE`, then `MADV_DONTNEED` ([madvise](https://man7.org/linux/man-pages/man2/madvise.2.html)) |
| macOS | `mach_vm_map` | `MADV_FREE_REUSABLE`, the only call that lowers `phys_footprint` |
| Windows | `VirtualAlloc2` with placeholders | `MEM_DECOMMIT` |
| Freestanding | caller-supplied arena | — |

- **Extras:** `MADV_POPULATE_WRITE` prefaulting, and `mremap` or placeholder growth for large buffers.
- **Huge pages:** opt-in and measured first. Go removed most of its huge-page use after regressions ([golang/go#63334](https://github.com/golang/go/issues/63334)).
- **Allocator:** don't adopt mimalloc wholesale. It adds tens of KB to a 16 KB hello world, and it can't hold our GC metadata.

**Leak rules:**
1. Every native resource has a heap layout with a sweep hook, plus a Node-defined lifetime.
2. No permanent roots.
3. Caches are bounded or weak.
4. All native bytes are charged to the GC.
5. Isolate teardown is complete in leak-check builds.

**CI proof:**
- ASan/LSan runs over the runtime and corpus, with GC chunks registered as root regions.
- RSS bound at 1× against 10× iterations under GC stress.
- Fd and handle counts before and after.

## 8. Wasm hosting, GPU and other possibilities

**Running Wasm from JS (`WebAssembly`, `node:wasi`, components):**
- Module bytes known at build time compile ahead of time into the same LLVM module, via `wasm2c` or WAMR's LLVM AOT emitted as bitcode. They join LTO with the JS and the runtime, so unused exports are pruned and imports become direct calls, with no engine linked.
- Dynamic modules embed an existing engine (WAMR in C, or Wasmtime as `no_std` Rust), linked only when reachable.
- WASI maps onto the platform contract and the dispatcher.
- Components get typed bindings generated from WIT at compile time.

**GPU / WebGPU, not planned:**
- Node core has no `navigator.gpu` and no roadmap item. WebGPU in Node exists only as third-party Dawn add-ons ([npm `webgpu`](https://cdn.jsdelivr.net/npm/webgpu@0.4.0/README.md)).
- WinterTC's common API leaves it out.
- The feasibility notes are recorded: plain-JS kernels through the MLIR `gpu` dialect, using [Shokado](https://shokado.org/) for SPIR-V, AIR and DXIL or NVVM/ROCDL, and the offload rules on numbers and bounds.
- Revisit if Node or WinterTC adds WebGPU.

## 9. Large real projects

**Method:** the packaged x86-64 release build of `a370d447` compiled 18 well-known npm projects as-is. Each ran a deterministic driver task against Node, with a 10-minute compile limit. Shims were applied to copies only, to find second and third blockers.

**Results:**
- **Pass with the release as shipped:** semver (85 KB loaded) and json5 (46 KB).
- **Pass with the CI Intl provider or small shims:**
  - marked, markdown-it, acorn
  - js-yaml (`atob`)
  - lodash + date-fns (1.08 MB; 89 s compile, 764 MB)
- **Fail:** csv-parse, uglify-js, terser, zod, yaml, diff, ajv, ejs, handlebars, less, chalk+commander+yargs, prettier, eslint, @babel/parser and TypeScript.
  - @babel/parser: `check` exceeded 600 s at 2.1 GB on one 508 KB file.
  - TypeScript: after shims, `check` exceeded 600 s at 5.4 GB.
- **Speed of what passes:** passing binaries run in 0.00–0.03 s, against 0.03–0.27 s for Node.

Blockers, ranked by how many projects each one blocks:

| # | Blocker | Projects | Kind |
|---|---|---|---|
| 1 | Missing web globals: `atob`/`btoa`, `TextEncoder`/`TextDecoder`, `URL`, `performance`, `navigator`, `File` | 8 | Node API |
| 2 | `console.log` rejects values the compiler can't prove are not an Error or `arguments` object; `console.dir` unsupported | 6 | Compiler + API |
| 3 | Runtime code generation (`new Function`, `Function.apply`). It **fails at run time instead of compile time**, which violates principle 4 | 5 | Language |
| 4 | Unsupported built-in modules even inside try/catch or lazy paths: `assert`, `tty`, `perf_hooks`, `crypto`, `child_process`, `worker_threads` | 5 | Node API |
| 5 | Front-end compile time and memory grow superlinearly: about 0.5 MB of input takes 4–10 minutes | 4 hard-blocked | Compiler |
| 6 | The Intl provider is missing from the release package | 4 | Packaging |
| 7 | "Observable global lookup" makes Intl, JSON or console calls compile errors across the whole program: `global.x`, `globalThis[k]`, `Function('return this')()`, non-literal `require()` | 4 | Compiler |
| 8 | Diagnostics fire in dead or `typeof`-guarded code | worsens 3 more | Compiler |
| 9 | Singletons: reading `Error.stack`, `process.stdin`, and runtime-only gaps (`Buffer.allocUnsafe` is a run-time TypeError, a silent divergence) | 1 each | Mixed |

## 10. What LLVM and MLIR already do

Pipeline today (`crates/tsllvm-backend/cpp/Backend.cpp`):
- **LLVM:** `buildPerModuleDefaultPipeline` with default-constructed `PipelineTuningOptions`, which leaves **SLP vectorization off**. PGO is not wired, and no pass plugins or extension-point callbacks are registered.
- **Runtime build:** the runtime bitcode is built at `-O2` without `-flto`, so it runs the full pipeline twice. The LTO pre-link and post-link pipelines are not used, and `RuntimeImport.cpp` hand-rolls what ThinLTO import does.
- **MLIR:** the pipeline is canonicalize, SplitSuspensions, LocalizeEntrySlots, mem2reg, canonicalize, CSE and DynToLLVM. `dyn` lacks `CallOpInterface`, `DialectInlinerInterface` and the `Destructurable*` interfaces, so the MLIR inliner, SCCP, SROA and dead-value removal can't run on it.
- **Facts LLVM gets:** almost none. Only TBAA on private slots and FFI attributes are emitted.
  - The GC allocator `heap_alloc_layout` is an inlined bump allocator, so LLVM can never delete or stack-promote a JS allocation.
  - `ProgramHeapRoots.inc` takes the address of every module slot before optimization, which blocks GlobalOpt.

**Free once we emit the right IR or turn a switch:**
- SLP vectorization
- FunctionSpecialization on literal constants
- MergeFunctions
- removing allocations, via `allockind`, `allocsize` and `alloc-family` on an opaque allocation call
- GlobalOpt over module slots (emit the root table after optimization)
- LICM and vectorization (feed TBAA, `!range`, `noundef` and `!invariant.group` on shape loads)
- HotColdSplitting and machine function splitting (`cold` and `!prof` on guard and IC-miss edges)
- the LTO pre/post-link split, ThinLTO, and PGO with a shipped runtime profile

**Borrow:**
- Julia's [AllocOpt](https://github.com/JuliaLang/julia/blob/master/src/llvm-alloc-opt.cpp), which deletes or stack-promotes non-escaping GC allocations field by field. Its late-GC-lowering pattern and CPU multiversioning pass also apply.
- Kotlin/Native's redundant-safepoint removal.
- [Alive2](https://github.com/AliveToolkit/alive2) to validate the facts we emit, and [Souper](https://github.com/google/souper) offline.
- llvm-reduce and mlir-reduce, UBSan and ASan.

**Must own:** JS semantics (shapes, ICs, watchpoints, getters, Proxy), JS-level escape analysis, the GC and safepoints, the heap-image evaluator, and allocation-site profiling.

## 11. Compile-time evaluation (no new syntax)

[Prepack](https://github.com/facebookarchive/prepack), archived in 2022, abstractly interpreted module initialization in a second implementation of JS. It never became complete, and the heap it rebuilt as JS was often larger than the code it replaced.

tsllvm instead runs the compiled module initializers themselves at build time, in a sandboxed ORC isolate. This follows GraalVM's [image heap and its class-initialization rules](https://www.graalvm.org/latest/reference-manual/native-image/optimizations-and-performance/ClassInitialization/) and [Wizer](https://github.com/bytecodealliance/wizer)/[weval](https://arxiv.org/abs/2411.10559).

- **Admission:**
  - Binding-time analysis over the closed world admits only initializers with no host effects. The intrinsic manifest gains `pure`, `foldable`, `reads-env` and `effects` facts for this.
  - Host stubs trap on any I/O, clock, randomness or environment read, which aborts that module's snapshot.
  - A throw, top-level await or cycle keeps the module at run time.
- **Heap image:**
  - Deeply immutable results go into `.rodata` as static roots.
  - Everything else goes into copy-on-write `.data` with ordinary shapes and watchpoints.
  - Hash seeds, weak targets and native resources are excluded.
- **Specialization:** Zig-style comptime is inferred from binding-time facts, not written by the user. Values specialize through clones keyed on static arguments, using LLVM FunctionSpecialization where possible.
- **Testing:** every program runs against Node with the snapshot on, off and deliberately wrong.
- **Typical wins:** semver's regex tables, mime maps, style maps and frozen enums.

## 12. Per-site and per-instance strategies

Strategies are chosen per site, per instance and per operation, in the style of Zig's explicit allocators, but never by the user.

- **Mechanism:** this exists already. `tsllvm_rt_link_features` becomes a constant after linking, so LTO deletes the strategies that weren't chosen.
- **Allocation sites:** each one gets an MLIR attribute choosing SSA/scalar, stack, `using` region, immortal pretenured, or heap.
- **Runtime structures** (Map, array, string builder, buffer) take an explicit allocator or strategy context instead of a global `malloc`.
- **Operations** choose a RegExp engine per pattern, number formatting per call, and atom versus seeded hashing per map.
- **Layout policies** (value encoding, object layout) need separate bitcode variants, so keep them to two or three.
- **When to specialize:** only with a proof and a cost model, under a global code-size budget. A choice that could change behavior needs a proof or a built-in escalation path, such as a deferred GC that turns on at a byte threshold.
- **Decisions** are deterministic functions of program facts, the target and an optional PGO profile. `-v` prints each decision and its reason.
- **Tuning:** corpus tuning produces frozen, reviewable decision rules, in the style of [MLGO](https://llvm.org/docs/MLGO.html).

## 13. Metaprogramming inside the codebase

- **Latent bug:** `crates/tsllvm-frontend/build/intrinsic_registry.rs` assigns intrinsic IDs by string-splitting `runtime/abi/tsllvm_intrinsics.def` and counting rows. It ignores `#ifdef` blocks, and no check ties the result to the C enum. Generating the table with the clang preprocessor and adding `_Static_assert`s fixes it.
- **Generate rather than hand-write:**
  - about 100 runtime-call lowering patterns (62 files) from an ODS field or a `.def`
  - Node argument validation (84 call sites in 16 files) from a per-API manifest plus C ports of Node's `validators.js`
  - Web API bindings from WebIDL with [webidl2.js](https://github.com/w3c/webidl2.js)
  - one-byte/two-byte string, element-kind and typed-array variants by including one kernel twice
- **One CacheIR-style IC description** (a `.def`) generates the guard ops, the miss recorder, the LLVM lowering and later copy-and-patch stencils.
- **Rewrite rules:** only 10 of 252 `dyn` ops have folders. Add [PDLL](https://mlir.llvm.org/docs/PDLL/) rules verified with Alive2 or SMT, and use egglog offline to discover candidates.
- **Tests:** a matrix generated from the manifests, a Fuzzilli-style fuzzer IR, [ESMeta](https://github.com/es-meta/esmeta) as a second oracle, and nightly mutation testing.

## 14. Layered memory management instead of a traditional GC

Plain JS/TS with no new syntax. Most objects never reach a collector:

| Layer | Mechanism | Sources |
|---|---|---|
| L0, compile time (no runtime code) | Allocation sinking and scalar replacement; stack allocation for objects that don't escape; proven `using` and turn regions; an immortal build-time heap image (intrinsics, shapes, atoms, literals, frozen module-init graphs) that skips RC | [LuaJIT sinking](http://wiki.luajit.org/Allocation-Sinking-Optimization), [Julia AllocOpt](https://github.com/JuliaLang/julia/blob/master/src/llvm-alloc-opt.cpp), [PEP 683](https://peps.python.org/pep-0683/) |
| L1, ownership RC with reuse (where escape is unknown) | Non-atomic sticky counts (D3); Perceus drop-guided reuse with frame-limited borrowing; a lazy-decrement queue bounds cascades; objects of acyclic shapes are freed when their last reference dies | [Perceus](https://www.microsoft.com/en-us/research/publication/perceus-garbage-free-reference-counting-with-reuse/), [Counting Immutable Beans](https://arxiv.org/abs/1908.05647), [Lobster](https://aardappel.github.io/lobster/memory_management.html) |
| L2, cycle-only backstop | Trial deletion only for may-be-cyclic shapes, computed per shape from every store site in the closed world, with an adaptive threshold; needs no stack scan | [Nim ORC](https://nim-lang.org/blog/2020/12/08/introducing-orc.html), Bacon–Rajan |
| L3, emergency | The existing non-moving mark-sweep, run cold for sticky overflow and near-OOM | [gc.md](../docs/gc.md) |

**Weak references:**
- WeakRef and FinalizationRegistry use a side-table bit. A free clears the weak slots and queues cleanup on the dispatcher.
- WeakRef KeptAlive is a counted +1 released at the host checkpoint.
- Ephemeron cycles fall to L2.
- Difftests accept every spec-allowed timing.

**Node's out-of-memory behavior:** live bytes are counted against Node's heap limit. Reaching the limit runs L2 and then L3, and finally prints Node's fatal message.

**Runtime left:** about 4–6 KB beyond the allocator, and zero for programs that never allocate.

**Predicted effects (estimates):**

| Workload | Now | Predicted |
|---|---|---|
| 1 GB probe | 1,040 MB | a few MB |
| Splay | 307 MB | 100–150 MB |
| DeltaBlue | 143 MB | 70–90 MB (its cycles go to L2) |
| class-layout | 200,800 allocations | 0 allocations |

**Gate:** before adding RC, a heap-census mode records per shape how much dies within a turn and how much sits in cycles. Add RC only if most bytes are in shapes that can't form cycles. Otherwise stop at L0 plus a better tracer.

**Rejected:**
- process or request resets, because state that persists across requests is observable in Node
- Vale, Hylo and Austral-style inference, because they need language restrictions
- hardware tags, which NaN-boxing already uses
- deferred RC (LXR) as the core, because it loses `rc==1` reuse

## 15. JS operations mapped onto LLVM intrinsics with exact semantics

Checked against [LangRef](https://llvm.org/docs/LangRef.html) and ECMA-262, including NaN, −0, infinities and rounding:

| JS operation | Lowering | Notes |
|---|---|---|
| Math.max/min | `llvm.maximum`/`minimum` | Exact (NaN propagates, −0 < +0); never `maxnum`. Today: a variadic runtime loop |
| Math.round | `floor`, then select on `x−floor ≥ 0.5`, then `copysign` | Exact and branch-free; avoids the 0.49999999999999994 bug |
| Math.sign, fround, f16round, clz32 (`ctlz`, zero not poison), imul (`mul i32`) | Inline | Exact. Today: runtime calls |
| floor, ceil, trunc, roundeven | Already intrinsics | They become libm calls because the default CPU is generic x86-64 without SSE4.1 (`Backend.cpp:269`) |
| ToInt32/ToUint32 | `fptosi.sat.i64` then truncate, when \|x\| < 2^63; AArch64 `fjcvtzs` | Exact. Never use `fptosi.sat.i32`, which saturates instead of wrapping |
| Uint8ClampedArray store | `roundeven` + `fptoui.sat.i8` | Exact |
| DataView get/set | Unaligned load + `bswap` select | Today: a byte loop |
| TypedArray fill | `memset` or a typed loop | Today: a type switch per element |
| TypedArray indexOf/includes | Per-type loops | Mind SameValueZero vs strict equality on NaN and −0 |
| String indexOf | First-unit scan, then memcmp | Today: naive O(n·m) |
| Checked int32 multiply | `smul.with.overflow` | Needs a −0 guard |
| sin, cos, exp, log, cbrt | Keep fdlibm | The LLVM intrinsics use host libm and constant folding, which differ from V8 in the last bit |
| Math.sumPrecise | Shewchuk | Neumaier is not correctly rounded |

**Never use** constrained FP intrinsics, or `reassoc`/`nsz`/`nnan` flags without proof.

**Ecosystem settings to adopt:**
- Rust-style `noundef`, `range`, `nonnull` and `dereferenceable` on generated functions.
- Cold `!prof` on exception checks.
- At `-Oz`: MergeFunctions plus the machine outliner.
- Strip, or zstd-compress or split DWARF (about 1.6 MB per binary).
- `--icf=all` with lld.
- Julia-style `llvm.loop.parallel_accesses` on typed-array loops only when the views are proven distinct.
- `target_clones` on hot C kernels.

## 16. Lessons from Perry, scriptc, j8 and Bun

Shallow clones from 2026-12-01 were read, but nothing was built. The gains below are the projects' own claims or estimates. Each project departs from JS semantics in places, and those parts are excluded.
- **Perry:** frozen built-ins, `__proto__` as a plain store, a subset eval.
- **scriptc:** its typed tier throws on casts, has no FinalizationRegistry, and embeds Node islands.
- **j8:** a strong WeakRef.
- **Bun AOT:** read-only built-ins, a trusted `sideEffects:false`, and a runtime `ERR_FEATURE_REMOVED`.

**Easy:**

| Win | Source |
|---|---|
| SIMD first/last-unit scan or Horspool for `indexOf`/`includes`/`lastIndexOf` (currently O(n·m)) | Bun PR #49637 |
| `cold` call sites and `!prof` weights, re-applied after passes | Perry `inprocess/cold_paths.rs` |
| `noinline` entry and module-init calls from `main` | scriptc |
| `minsize` for cold and startup code | Perry: ≤0.8% runtime cost |
| A rodata pool for NaN-box constants | — |
| An integer fast path before Ryu | j8 |
| A Clinger fast path before the full decimal parser | scriptc |
| An `FICLONE`/`copy_file_range`/`sendfile` chain for `fs.copyFile` | Bun |
| A GC-every-Nth-allocation and fact-validation CI lane | Bun |

**Mid:**

| Win | Source |
|---|---|
| Object guard groups: one shape check answers up to 8 constant-key loads | scriptc |
| Fact-list redundant-guard elimination and LICM of shape guards | j8 |
| An I32 ⊑ F64 ⊑ Boxed lattice with interval proofs plus backward "int demand" | Perry `representation.md` |
| int64 loops with an exact double shadow | scriptc |
| A module graph prelinked at build time | Bun |
| Whole-program may-throw, so calls skip exception checks; frame records dropped when nothing reads `.stack` | scriptc |
| String cursor loops (`s = s.slice(k+1)`) | scriptc |
| JSON key-sequence→shape caches and per-shape stringify templates | j8, Perry |
| Stable radix sort for proven-pure comparators | scriptc |
| By-value captures for bindings assigned once | scriptc |
| Fusing Map get/has followed by set | scriptc |
| Append-in-place string buffers | j8 |
| Profile-ordered text and rodata | Bun: cold start 1.67 s → 0.69 s |
| Runtime-free tiny programs | Perry |
| simdjson-style stage 1 for large JSON | Bun |

**Hard:**
- a post-inlining cleanup chain: closure beta-reduction, store→load forwarding, scalar replacement, CSE across guards
- a per-function calling-convention plan (WebKit AOT)
- short strings inline in the NaN-box
- barrier elision once a generational GC exists

**Rust bindings:** keep the C++ MLIR/LLVM backend.
- **melior:** the MLIR C API can't define a dialect with interfaces. At most, a narrow C++ op-builder FFI could replace MLIR text parsing, if `mlir_parse` time warrants it.
- **pliron:** would add a third IR.
- **inkwell:** the C API lacks the pipelines, ORC and LTO APIs we use, and risks linking a second copy of LLVM.

## 17. Trusting TypeScript hints more, and automatic parallelism

**Model:** Luau native codegen, where a wrong annotation only costs speed, plus Grace on Moth, where transient checks become nearly free once they share existing guards.
- **Rejected:** throwing at typed boundaries, as Static Hermes typed mode, mypyc and Sorbet do.
- **Gradual-typing data:** Typed Racket, Reticulated and Nom favor one check at entry or the preheader, reused wherever it dominates.

**Trusted-hint tiers.** Every miss falls back to compiled generic code:
- **T1:** number versions for multiple parameters and whole loops; IntLike as int32; per-site miss counters that turn off a lying hint.
- **T2:** class and interface types predict shapes, checked by one entry guard so field access uses fixed offsets with no inline cache.
- **T3:** devirtualization from class types, using closed-world subclass sets and prototype watchpoints.
- **T4:** discriminated-union jump tables, and generics cloned per actual representation.
- **T5:** side exits for objects mutated partway through a function.

**Testing:** `TSLLVM_HINTS` gains `lie-shape`, `lie-int`, `lie-tag` and `lie-callee` modes plus an adversarial corpus (`as any`, `!`, structural lookalikes, alias mutation, getters, untyped callers).

**Expected:** 1.2–1.5× on typed application code, 2–5× on numeric kernels.

**Guarantee:** [principle 6](../docs/principles.md#6-typescript-is-never-slower-than-its-javascript). Hints never replace the JS analysis. A miss falls back to the type-erased program's code. Lying sites switch themselves off. CI checks that each build with hints on is never slower than its type-stripped build.

**Automatic parallelism.** Mozilla's River Trail and PJS were removed, so: no new API, and `-C par-report` explains decisions.
- **P1, runtime-internal (unobservable):** GC, JSON.parse indexing, large joins, base64/UTF-8, typed-array sort, crypto and zlib.
- **P2:** proven-pure loops over typed or packed numeric arrays, with exact reductions only (never float sums).
- **P3:** array methods with pure callbacks, and parallel stable sort for proven pure and consistent comparators.
- **P4:** speculation, deferred.

**Never parallelized:** shared or escaping objects, getters, Proxy, `Math.random`, clocks, I/O, or anything whose first failing index is observable.

**Testing:** `TSLLVM_PAR=off|on|force`, with randomized chunking, ordering and thread counts, a TSan build, and a corpus of cases that must stay serial.

## 18. Experimental languages: memory and data structures

**Easy:**
- edge-order marking with a prefetch window (Garner et al., ISMM'07: 20–30% less GC time)
- Swiss-table control bytes over a dense, insertion-ordered entry array for Map and Set, replacing per-entry nodes (Verstable, MIT, C)
- rapidhash, cached in the string header
- jeaiii itoa
- immortal one-unit and small-integer string caches
- Lean `@[specialize]`-style cloning of array higher-order functions per inline closure
- SWAR tag tables
- shape tries with a Bloom filter of atom ids
- SIMD sort for comparator-less typed arrays
- driftsort only for comparator-less all-primitive arrays (TimSort stays whenever a user comparator runs)

**Mid:**
- GoFree-style compiler-inserted frees (CGO'25)
- OCaml locality modes with "exclave" allocation in the caller's frame (ICFP'24)
- in-place updates for unique sources (Roc Morphic, which survives only on the `alpha4-rolling` tag)
- Koka FBIP/FP² reuse for reducer updates
- Futhark destination-passing for spreads, concatenation and template literals
- CTRC lazy RC (FLOPS'24) for constant-time frees
- Verona freeze-time SCC counting for frozen graphs (`verona-rt` `freeze.h`/`immutable.h`, MIT)
- Vale-style generational weak references
- sticky-mark-bit young-only collection
- TCMalloc Temeraire hugepage filling
- snmalloc remote-free queues
- BEAM-style shared off-heap payloads
- first-touch heap-image ordering
- simdjson-style structural indexing

**Hard:**
- Verona inferred regions with a strategy per region, plus a Lungfish dynamic region-escape check
- MaPLe hierarchical heaps for parallel loops
- Pony ORCA for Worker-shared frozen graphs
- automatic AoS→SoA conversion for arrays of one shape

**Rejected:**
- V autofree: unproven frees caused use-after-free bugs
- Austral, Carp, Hylo, Inko and Clean-as-types: they need annotations

**Refined design.** Regions are inferred and never declared: turn or request, loop iteration, call frame, and Worker isolate. Each picks arena, RC with reuse, or region-scoped tracing.
- A store that escapes a region escalates through a cold path.
- Frozen and immortal data use SCC counting.
- Workers are isolated ORCA-style, with zero-copy immutable payloads.
- Parallel loops use MaPLe leaf heaps.
- The tracer becomes young-only sticky-mark collection with prefetch.
- Collector state lives in side metadata, so the header stays at 8 bytes.

## 19. Giving LLVM every fact we have

Checked against LLVM 23.1.3 (`opt`/`llc`), the LangRef and MLIR `.td` files at `llvmorg-23.1.6`, plus small IR tests.

**What LLVM gets from us today:**
- TBAA on private slots, `nocapture`/`readonly` on cell arguments, one branch weight, and a cold, noreturn exception report.
- Nothing else: no weights on the exception or safepoint branches, no `switch` lowering, no `noundef`/`range`/`memory(...)` attributes.
- The runtime's IC miss isn't cold or `noinline`.

**LLVM 23 facts verified:**
- On by default at O2: DFA jump threading, ConstraintElimination, MergeICmps, ExpandMemCmp, LoopInterchange. CHR runs at O3.
- Off by default: IRCE, GuardWidening, LoopPredication, HotColdSplitting.
- Allocation removal works through an opaque `allockind`/`allocsize`/`alloc-family` call.
- `separate_storage` assume bundles forward stores.
- IRCE versions bounds checks on plain branches.
- HotColdSplitting outlines from `cold` alone.

**Doesn't fit as-is:**
- LoopPredication and GuardWidening need `llvm.experimental.deoptimize`, which is a research spike.
- `!callees` alone doesn't devirtualize, so tsllvm emits the guarded direct call.
- MLIR 23 can't express load `!nonnull`/`!range`/`!noundef`, `!callees`, `!unpredictable`, `allockind`, value-profile `!prof` or `preserve_none`. One translation hook covers these.

**Safety rules:**
- Every fact must be provable or dominated by a guard. TS hints become facts only on a guard's success edge (principle 6).
- Never emit `mustprogress`, since `while(true){}` must hang.
- Never put `nofree`/`nosync` on anything that can reach the GC, finalizers or worker synchronization.
- Never mark shape words `!invariant.load`; use `!invariant.group` with launder at transitions.
- A calling-convention mismatch is UB, so conventions are declared on the C definition.
- A `-C llvm-facts=check` build lowers every emitted fact to a trap-on-violation check for CI.

**Borrow:**
- rustc's universal `noundef`/`range`/`nonnull`
- Swift's runtime-function effects table and its constant-parameterizing MergeFunctions (suits near-identical closures)
- Julia's AllocOpt timing, IRCE-with-cleanup and alias-scope hierarchy
- Zig's branch hints
- Azul Falcon's widenable guards, later

## 20. Abandoned proposals we can do better

Most withdrawals came from one of three obstacles:
- open-world identity or separate compilation
- an always-on runtime barrier or invalidation cost
- user-facing API burden

tsllvm's closed world, compile-time analysis and no-syntax rule remove all three.

Status corrections:
- Lua's generational GC was removed in 5.3 and rewritten for 5.4.
- Odin's `#relative` moved to `core:relative`.
- JEP 401 value classes are a preview in JDK 28.
- P2786 was removed from C++26 and retargeted to C++29.
- Go arenas are on hold, and regions (#70257) are still open.

| Proposal | Why it stalled | tsllvm technique |
|---|---|---|
| [Valhalla value classes](https://openjdk.org/jeps/401), [Typed Objects](https://github.com/tschneidereit/proposal-typed-objects), BitC | Identity under separate compilation | Identity-free fixed-shape records flattened inline into arrays and parents when the closed world proves `===`, WeakMap, Map key and Proxy never observe identity; boxed on escape |
| Jai SOA, Odin `#soa` | Annotations; interior pointers | Inferred SoA for homogeneous record arrays read by hot field loops, with an AoS fallback version |
| Go request-oriented collector ([ISMM keynote](https://go.dev/blog/ismmkeynote)) | An always-on write barrier cost more than it saved | Macrotask regions: allocations not published to module slots or surviving closures die at task end; barriers only on unproven stores |
| Midori [error model](https://joeduffyblog.com/2016/02/07/the-error-model/), [P0709](https://wg21.link/p0709) | Ecosystem-wide ABI change | A per-function error ABI chosen from whole-program throw analysis: an error-register return on hot throwing paths (parsers), tables on cold paths |
| Swift [SE-0103](https://github.com/swiftlang/swift-evolution/blob/main/proposals/0103-make-noescape-default.md), [OxCaml](https://oxcaml.org/) local modes | Annotations across boundaries | Inferred borrowed-parameter summaries put callbacks to forEach, map, sort and executors on the stack |
| Go [arenas](https://github.com/golang/go/issues/51317), [regions](https://github.com/golang/go/discussions/70257), [freegc](https://go.googlesource.com/proposal/+/master/design/74299-runtime-freegc.md) | API pollution, dynamic barriers | Compiler-inserted frees of dead backing stores, builder scratch and intermediates |
| [Records & Tuples](https://github.com/tc39/proposal-record-tuple), now [Composites](https://github.com/tc39/proposal-composites) | A new primitive with O(n) `===` | Internal tuple keys for `m.get(a+","+b)`-style composite keys that never escape; hash-consing of deep-frozen literal graphs whose identity is never observed |
| Jai/Odin [relative pointers](https://www.gingerbill.org/article/2020/05/17/relative-pointers/) | Rare use; C ABI | Base-relative 32-bit references inside the heap image |
| Singularity exchange heap | Needed linear types | `postMessage`/`structuredClone` of an unaliased, dead-after graph becomes a move |
| Jai context temporary allocator | A language feature | A per-task temporary bump area for JSON, sort, RegExp and formatting scratch, reset at task end |
| SpiderMonkey TI ([removed 2020](https://hacks.mozilla.org/2020/11/warp-improved-js-performance-in-firefox-83/)) | Runtime memory and invalidation | Its definite-properties analysis and type sets as compile-time facts |
| V8 allocation mementos (ISMM 2015) | Memento overhead, deopt churn | Choose each allocation site's final elements kind statically, with no transitions |
| Zig async removal | LLVM coroutine bugs | Async frame elision for calls that are awaited immediately |
| Rust placement new, unsized locals; .NET 10 stack arrays | Unwinding and ABI | Construct in place in the destination slot; guarded `alloca` for non-escaping `new Array(n)` |
| Value types / operator overloading | Syntax | BigInt unboxed to i64 or i128 under `asIntN`/`asUintN` or a proven range |
| [Shared Structs](https://github.com/tc39/proposal-structs), [PEP 683](https://peps.python.org/pep-0683/), P2786 | Semantics, incref branches, definitions | Inferred fixed layouts; no RC code on image objects; evacuating sparse pages that the conservative stack scan doesn't pin |

## 21. Revisiting rejected decisions as hybrids

Rule: a rejected technique is recorded with the condition that blocked it, and revisited as part of a hybrid when that condition changes. A sweep of every rejected, deferred and superseded decision in the repo found 65 items.

Corrections:
- `TZ` caching was superseded by #413, not abandoned.
- MergeFunctions saved 0 bytes in #665.
- Copy-and-patch remains planned for runtime eval.
- Vale, Hylo and QTT-style grades are already revived as inferred facts in [memory.md](../docs/design/memory.md).

**Revivals to schedule:**

| # | Item | Hybrid | Trigger |
|---|---|---|---|
| 1 | fast_float (closed: 6 executables over the size gates) | Clinger fast path inline; Eisel–Lemire linked only when dynamic decimal strings with a fraction or exponent are reachable; split ToNumber(string) link demand from generic coercion | Now: 38 ms vs 76 ms (Node 68 ms) on mixed arithmetic |
| 2 | Atomics (#515, deferred) | Complete for a single isolate: data ops; `wait` as a futex-timed sleep; `notify` returns 0; `waitAsync` on the dispatcher timer | Now: 312 Test262 variants |
| 3 | JS-visible Error.stack (#513; #470–#506 closed) | Logical frames linked only when `.stack` is reachable; drop the records otherwise | Now: console paths in 6 of 18 projects |
| 4 | atob/btoa, TextEncoder/TextDecoder (deferred) | simdutf as demand-linked bitcode | Now: 8 of 18 projects |
| 5 | ICU4X as default (rejected for Node parity) | Provider chosen per service and locale when the closed world proves the locale set and the difftest shows ICU4X byte-identical; ICU4C otherwise | Literal locale set ⊆ verified table |
| 6 | Encoding choice (open) | Pick NaN-box or JSC encoding per program from a float-density fact | Encodings differ by >10% on a category |
| 7 | Swiss-table Map/Set (deferred) | Per instance: linear dense entries up to about 8, Swiss index above that | Map/Set lookup >5% of samples |
| 8 | `preserve_none` (MLIR 23 lacks it) | Emit through the F.6 translation hook for resume and tail chains | F.6 lands |
| 9 | Machine outliner, HotColdSplitting (slower or unmeasured) | Driven by branch weights, then PGO | Weights or PGO in place |
| 10 | Deoptimize-based guard widening | Widenable conditions only where the deopt target is the loop-preheader generic entry, lowered to `musttail` | Guards >5% of hot-loop samples |
| 11 | Hardware tagging (rejected for values) | AArch64 MTE/TBI in a `-C memory=check` build to catch an unsound static free | MTE runner available |
| 12 | Copy-and-patch | Stencils from the runtime bitcode, reusing the RegExp emitter's W^X publication path | Unbounded eval blocks 5 of 18 projects |

**Still rejected, with the blocking condition:**
- **SVF:** AGPL in an MIT project.
- **Statepoints and the non-integral address space:** crash bugs, and the default memory mode has no stack scan to feed them.
- **Wasm GC through LLVM:** no LLVM types. Revive if LLVM adds GC reference types.
- **CHERI:** a NaN-box can't hold a capability.
- **OS ICU as the default:** no Node parity on any OS.
- **Semantic divergences:** frozen built-ins, throwing typed boundaries, an interpreter fallback, fast-math, V autofree.
- **Weak cases:** JSIR, tsrs in process, melior/pliron/inkwell, Cranelift, mimalloc wholesale.
