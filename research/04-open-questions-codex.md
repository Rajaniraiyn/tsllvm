# tsllvm architecture decisions

## 1. Close the deployment graph and compile packages separately

### Recommendation

Default to a closed AOT deployment graph covering the app, its reachable package instances, and the selected host standard library. Keep package compilation reusable and treat mutable JavaScript state as open even when the code graph is closed.

### Design

- **Resolve the host graph.** Key modules by host identity, including importer context and resolution conditions. Preserve Node's ESM live bindings, temporal dead zones and top-level await, plus CommonJS's lazy execution, partial exports in cycles and cache behavior. Compile Node's reusable JavaScript library code through the same pipeline, with native bindings for libuv, Buffer backing stores and other host services. Use the browser's resolution and host rules in the browser target. [Node.js package resolution](https://nodejs.org/api/packages.html)
- **Put a semantic linker before LLVM.** Cache relocatable MLIR, generic native code and per-function summaries for each package instance. Summaries carry exports, call targets, effects, captured bindings, escape/borrow facts and invalidation dependencies. Solve the summary graph by strongly connected component, import selected bodies under a budget, and compile affected partitions in parallel. Key reused outputs on compiler/target/runtime ABI, resolution inputs and the exact imported bodies or facts consumed. Run LLVM ThinLTO afterward for machine-level optimization. [Johnson, Amini and Li, ThinLTO (2017)](https://research.google/pubs/thinlto-scalable-and-incremental-lto/)
- **Compile bounded dynamic code without moving its execution.** Dispatch finite strings or specifiers through build-generated tables, including explicit glob manifests. Preserve coercion, intrinsic identity checks, direct eval's live lexical/private environment and sloppy binding rules, and the constructor's realm. Report syntax failures at execution time. Deny unresolved string compilation with `EvalError` through `HostEnsureCanCompileStrings`. For blocked `import()`, reject its promise with `EvalError` through the module loader policy and preserve ordinary host errors for normal resolution failures. [ECMA-262 string compilation](https://tc39.es/ecma262/2026/multipage/global-object.html#sec-hostensurecancompilestrings) · [ECMA-262 dynamic import](https://tc39.es/ecma262/2026/multipage/ecmascript-language-expressions.html#sec-import-calls)
- **Use explicit loading and snapshot boundaries.** Load precompiled plugins through a versioned boxed ABI and compile newly admitted source through the same pipeline in JIT mode. For IR re-specialization, publish ORC versions through entry cells and keep generic AOT entries callable. Guard revocable assumptions with shape or dependency epochs, rechecking after calls that can mutate them. Snapshot relocatable templates and proven replay-safe initialization, creating fresh realm-local identities and running environment-, I/O- and scheduling-dependent initialization on its normal path. [LLVM ORC v2](https://llvm.org/docs/ORCv2.html) · [Node.js startup snapshots](https://nodejs.org/api/v8.html#startup-snapshot-api)

### Why this beats the alternatives

A summary linker captures cross-package facts without a monolithic rebuild. Stable generic entries let independently compiled packages and plugins coexist with direct calls to private, proven targets. An opaque call limits the facts the optimizer can retain through that call.

### Risks and mitigation

Dynamic loaders, reflection and native callbacks can expose more of the graph than a syntactic walk sees. Keep opaque effects conservative and retain anything the host can still name. Implement Node-API as the native addon boundary. Addons tied directly to V8 internals require a port or a separately engineered compatibility layer. [Node-API ABI guarantees](https://nodejs.org/api/n-api.html#implications-of-abi-stability)

### Milestone 1

Ship an AOT fixture with ESM/CJS cycles, a glob import, direct eval and a package-backed TCP-to-file stream using Buffer. Differential-test lifecycle and errors against Node and measure leaf edits, exported-summary edits and clean builds.

## 2. Use TypeScript to propose specializations and prove them in IR

### Recommendation

Erase type-only syntax and use annotations as profitability hints. Give specialized code the same unboxed ABI and unchecked operations it would get from a sound type system whenever analysis or a dominating guard proves the necessary runtime facts.

### Design

- **Represent facts explicitly.** In JS MLIR, track tags, numeric ranges, object shapes, property descriptors, prototype dependencies and memory effects. Infer from allocations, actual control flow, intrinsics and validated callee summaries. Treat `any`, casts, variance and declaration files as sources of hints only. Shape proves a layout under its descriptor invariants. A mutable slot's value type needs its own proof.
- **Check at the widest safe scope.** Dispatch once at an exported entry or call site when argument tags suffice. Check mutable properties at their actual use if aliasing, getters, proxies or re-entry can change the facts. Guards inspect internal metadata without invoking user code. Inside a proven region, use dominance, range analysis and effect-aware hoisting to erase repeated checks. Allow the JIT to choose new versions from profiles under the same rules.
- **Resume in compiled code.** Side exits pass live values and ownership to a generic native block at the same semantic point. If a getter already ran, carry its result across the exit. For example, a loop can keep an integer accumulator unboxed while tag and range proofs hold. On overflow, continue with Number semantics. A failed speculation on an operand uses the original JS operation and its coercion and exception order.

### Why this beats the alternatives

Deep membranes can change identity and interop. Shallow entry checks cannot establish future contents of an aliased object. Transient use-site checks offer good placement for guards, but their usual failure behavior adds runtime type errors. Static Hermes deliberately strengthens typed semantics. Keep that style of contract explicit in source or a separate dialect, outside normal JS/TS compilation. [Vitousek and Siek, Gradual Typing in an Open World (2016 preprint)](https://arxiv.org/abs/1610.08476) · [Static Hermes typed language](https://github.com/meta/hermes/blob/static_h/doc/TypedLanguage.md)

### Risks and mitigation

Limit clone budgets and use profile data to avoid specializing unstable sites. Verify proof dominance and effect dependencies in IR. Differential-test guard exits with re-entrant getters, proxies, prototype changes, lying declarations, array holes, NaN and negative zero.

### Milestone 1

Compile a cross-package numeric loop and a stable-shape field load with native generic counterparts. Verify LLVM output uses unboxed operations in the proven region and compare effects and results with Node on both paths.

## 3. Own reference counting and the cycle backstop

### Recommendation

Build a custom non-moving heap per JS isolate, with compiler-guided RC and a precise, stop-the-isolate tracing backstop first. Add bounded local trial deletion for ordinary cycles once the tracing implementation can serve as a correctness oracle.

### Design

- **Make ownership part of lowering.** Give SSA values owned and borrowed conventions and encode edge kinds in object descriptors. Elide balanced RC pairs when a dominating owner survives all uses, including re-entrant calls and exceptional exits. Stack/region-allocate proven non-escapers and expose their outgoing heap edges to tracing. Reuse storage only with proven lifetime, uniqueness and identity conditions, including weak and native observers. Heap stores, suspended frames and handles must preserve the RC accounting contract. [Reinking et al., Perceus (2021)](https://www.microsoft.com/en-us/research/uploads/prod/2021/06/perceus-pldi21.pdf)
- **Use exact roots and conditional edges.** Start with compiler-emitted shadow roots at safepoints, including native handles, jobs and suspended frames. Trace through WeakMap ephemerons to a fixed point. Count ephemeron value holds for prompt RC safety, but trace them conditionally on a live table and key. Batch-reclaim the dead set and reconcile decrements into survivors. Clear weak targets before reuse, retain constructor and successful `deref` targets until the host's `ClearKeptObjects` boundary, and schedule registry cleanup on the owning agent. Move hot code to LLVM statepoint stack maps without relocation. [ECMA-262 weak-reference processing](https://tc39.es/ecma262/2026/multipage/executable-code-and-execution-contexts.html#sec-processing-model-of-weakref-and-finalizationregistry-targets) · [LLVM statepoints](https://llvm.org/docs/Statepoints.html#simplifications-for-non-relocating-gcs)
- **Keep ordinary RC local.** Workers use separate JS heaps and structured clone or transfer. Share `SharedArrayBuffer` backing stores through atomic native lifetime management, with JS wrappers owned locally. For trial deletion, buffer nonzero decrements and subtract internal strong edges in scratch counts at safepoints. Treat unresolved conditional holds conservatively and route ephemeron cycles, oversized candidates and heap pressure to exact tracing. [Node.js workers](https://nodejs.org/api/worker_threads.html) · [Bacon and Rajan, Concurrent Cycle Collection (2001)](https://citeseerx.ist.psu.edu/document?doi=bbc24d224416a66bb0431194a85ea9139bd18ce6&repid=rep1&type=pdf) · [Nim ORC](https://nim-lang.org/docs/mm.html)

### Why this beats the alternatives

The compiler and collector share one ownership contract. MMTk/LXR is a serious benchmark, but adopting LXR wholesale would require reconciling its deferred/coalesced counting and barriers with prompt reuse and compiler-elided counts. Starting with concurrent trial deletion would make mutation races part of the first correctness proof. [Zhao, Blackburn and McKinley, LXR (2022)](https://arxiv.org/abs/2210.17175)

### Risks and mitigation

Budget zero-count cascades and local cycle work. Measure RC traffic, fragmentation, heap size and tail pauses on server and allocation-heavy workloads. If pressure traces dominate pauses, add concurrent marking with a snapshot-at-the-beginning barrier and a short stop for reconciliation and weak processing.

### Milestone 1

Implement exact roots, non-atomic local RC and stop-the-isolate collection. Stress forced collections at safepoints with cycles, ephemeron chains, weak targets, thrown exceptions and async/native handles. Validate optimized ownership against an RC-elision-disabled build.

## How the decisions interact

Carry the same effect, representation and ownership facts through package summaries, AOT versions and ORC recompilation. A guard miss must restore valid native ownership and root state as well as boxed values. This lets the semantic linker specialize hot paths across packages while preserving a complete native path through callbacks, plugins and changing runtime state.
