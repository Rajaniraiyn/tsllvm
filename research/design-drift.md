# Design drift audit

Current review covers main through `3a1ce22f`. The earlier audit below
records the decisions and review comments from the first integration.
See the [synthesis](00-synthesis.md#implementation-on-main) for the current
contracts and the [measurement record](measurements.md) for CI evidence.

## Consolidation follow-up

- The async generator receiver fix keeps the native request Promise
  and shared rejection machinery. The new fixtures also check diagnostic
  text for invalid delegation methods. [#181](https://github.com/Rajaniraiyn/tsllvm/pull/181)
- The product's exception section was behind the implementation.
  Supported fatal primitive paths already carry source excerpts, and
  the Error constructor has replaceable stack settings. The ordinary
  logical frame formatter landed separately. Call scope capture,
  lazy stack observation and fatal object diagnostics remain open.
  [#122](https://github.com/Rajaniraiyn/tsllvm/pull/122),
  [#266](https://github.com/Rajaniraiyn/tsllvm/pull/266),
  [#273](https://github.com/Rajaniraiyn/tsllvm/pull/273),
  [#278](https://github.com/Rajaniraiyn/tsllvm/pull/278),
  [#513](https://github.com/Rajaniraiyn/tsllvm/issues/513)
- Three ready PRs carried the same change to RegExp link demand for
  logical frame records. The exemption landed in #180. Its new syntax
  diagnostics also use the parser's UTF-16 input offset in the shared
  RegExp compiler. #517 added a direct assertion that the standalone
  object needs no archive. Both entries now appear twice in the same
  operation list. The C-library work can use the rule on rebase.
  [#180](https://github.com/Rajaniraiyn/tsllvm/pull/180),
  [#517](https://github.com/Rajaniraiyn/tsllvm/pull/517),
  [#180 review](https://github.com/Rajaniraiyn/tsllvm/pull/180#issuecomment-7304467807),
  [#297 review](https://github.com/Rajaniraiyn/tsllvm/pull/297#issuecomment-7304467763)
- The general runtime-feature and RegExp link-demand scans each list
  operations that cannot introduce provider demand. The logical stack
  regression exposed the maintenance cost of those overlapping lists.
  Share the facts for transparent operations and keep each provider's
  semantic demand rules in its own analysis.
  [#520](https://github.com/Rajaniraiyn/tsllvm/issues/520)

## December 1 review

| Area | What landed on main | Work still open |
|---|---|---|
| Shared slots and layouts | Private binding slots get LLVM TBAA after escape analysis. Runtime call attributes also survive the precompiled-runtime boundary, so LLVM can hoist a watchpoint read out of a loop proven free of clobbers. The heap traces storage through the existing object, slot and frame contracts. [#307](https://github.com/Rajaniraiyn/tsllvm/pull/307), [#141](https://github.com/Rajaniraiyn/tsllvm/pull/141), [#195](https://github.com/Rajaniraiyn/tsllvm/pull/195) | Broader interprocedural facts, general ownership inference, and dependency-backed prototype caching. |
| Heap and weak edges | Linux executables on the supported ABIs collect at host boundaries and at eligible loops in the generated entry. WeakMap runs an ephemeron fixed point. Kept objects survive through checkpoints and registry cleanup enters the foreground dispatcher. The CommonJS cache and loader records publish roots. [#159](https://github.com/Rajaniraiyn/tsllvm/pull/159), [#163](https://github.com/Rajaniraiyn/tsllvm/pull/163), [#201](https://github.com/Rajaniraiyn/tsllvm/pull/201), [#203](https://github.com/Rajaniraiyn/tsllvm/pull/203), [#382](https://github.com/Rajaniraiyn/tsllvm/pull/382) | General active-frame safepoints and FFI ownership. An opaque FFI allocation disables collection. |
| Execution and diagnostics | Top-level await uses module evaluation state and native suspension. Lexical and loop async disposal reuse the finalizer and Promise reaction paths. Source locations survive lowering and can produce native DWARF. [#222](https://github.com/Rajaniraiyn/tsllvm/pull/222), [#389](https://github.com/Rajaniraiyn/tsllvm/pull/389), [#391](https://github.com/Rajaniraiyn/tsllvm/pull/391), [#100](https://github.com/Rajaniraiyn/tsllvm/pull/100), [#105](https://github.com/Rajaniraiyn/tsllvm/pull/105) | General completion providers, workers, broader private-frame proofs, and logical JS stack work. |
| Link view and built-ins | Closed CommonJS requests share the compiled graph and observable cache. ESM re-exports and namespaces preserve the relevant live binding or CommonJS snapshot semantics. Typed-array constructors use the intrinsic manifest. Locale method values use ordinary lookup and native provider entries. [#267](https://github.com/Rajaniraiyn/tsllvm/pull/267), [#313](https://github.com/Rajaniraiyn/tsllvm/pull/313), [#344](https://github.com/Rajaniraiyn/tsllvm/pull/344), [#188](https://github.com/Rajaniraiyn/tsllvm/pull/188), [#452](https://github.com/Rajaniraiyn/tsllvm/pull/452), [#453](https://github.com/Rajaniraiyn/tsllvm/pull/453) | Cached package summaries, unbounded native dynamic source, and provider reachability through unknown keys. |

`Error.isError` uses the Error static-method registry and the existing
heap brand predicate. Changing an Error's prototype keeps its brand.
A proxy wrapper has its own brand. Ordinary lookup still exposes
replacement and lets a saved native method retain its identity.
[#394](https://github.com/Rajaniraiyn/tsllvm/pull/394)

The TypeScript corpus runner now checks hints off, AST-only hints, and
checker-assisted hints against the same Node result for the selected
workloads. The report records each mode's verdict, timing and size.
This applies the value-facts design's hint-independence check to corpus
programs alongside the differential fixture matrix.
[#306](https://github.com/Rajaniraiyn/tsllvm/pull/306)

The native Intl formatters share a length-delimited UTF-16 result
helper which validates the result, copies into the JS string and
releases the provider buffer. RelativeTimeFormat keeps its service's
error conversion. The CI main-health guard extends the existing path
planner, with an explicit override for repair PRs.
[#321](https://github.com/Rajaniraiyn/tsllvm/pull/321),
[#464](https://github.com/Rajaniraiyn/tsllvm/pull/464)

The non-moving collector uses exact root publication at the entry-loop and
host boundaries where sweep runs, together with typed edges from suspended
owners. The conservative native stack visitor is available for supported
Linux ABIs. It cannot replace the compiler's root publication at an
arbitrary LLVM call site. Restricting sweep to certified boundaries gives
weak references and reclamation before general active-frame safepoints.
[Native heap design](../docs/gc.md)

The old unconditional `localeCompare` spelling gate is gone. The guarded
call lowers an ordinary lookup and invoke for other receivers. Issue #186
also tracks the separate console spelling gate, which still exists.
The new locale coverage has a different reachability gap: #461 detects
literal computed keys for primitive locale methods, while runtime keys or
reflection can expose the same registered methods without retaining the
provider. Follow the shared link view and retain a service if the possible
property targets include its intrinsic.
[#415](https://github.com/Rajaniraiyn/tsllvm/pull/415),
[#461](https://github.com/Rajaniraiyn/tsllvm/pull/461),
[#186](https://github.com/Rajaniraiyn/tsllvm/issues/186),
[#476](https://github.com/Rajaniraiyn/tsllvm/issues/476)

The review of #297 found a second source-location emitter and DWARF
path after #100 and #105 landed. The revised PR drops those changes
and focuses on completions and C library linking. #122 then landed the
first logical stack-record lowering. It adds opaque source PCs, compact
read-only records and a frame formatter. Front-end call scopes and
Error stack integration still need to connect to that ABI.
[#297 review](https://github.com/Rajaniraiyn/tsllvm/pull/297#issuecomment-7303335286),
[#122](https://github.com/Rajaniraiyn/tsllvm/pull/122)

## Earlier audit at `6771cd5`

### Implementation at that snapshot

| Area | Evidence on main | Remaining design work |
|---|---|---|
| Built-ins and mutation | The manifest generates stable intrinsic IDs and compiler/runtime entries. Static calls use native entries. Materialized functions and objects retain identity, and property and prototype mutation invalidate the original-state assumptions they affect. Iterator-close dependencies now follow the prototype chain. [#47](https://github.com/Rajaniraiyn/tsllvm/pull/47), [#58](https://github.com/Rajaniraiyn/tsllvm/pull/58), [#60](https://github.com/Rajaniraiyn/tsllvm/pull/60), [#78](https://github.com/Rajaniraiyn/tsllvm/pull/78) | Extend registration to remaining built-in families and share effect and escape summaries across guard consumers. |
| Slot and value facts | Locals promote to SSA, with native scalar or String-reference storage where proven. Capture copies and shared cells use binding proofs. Exact int32 loops have checked arithmetic and a compiled f64 path. [#46](https://github.com/Rajaniraiyn/tsllvm/pull/46), [#54](https://github.com/Rajaniraiyn/tsllvm/pull/54), [#59](https://github.com/Rajaniraiyn/tsllvm/pull/59), [#82](https://github.com/Rajaniraiyn/tsllvm/pull/82), [#91](https://github.com/Rajaniraiyn/tsllvm/pull/91), [#94](https://github.com/Rajaniraiyn/tsllvm/pull/94) | Extend facts across calls, module cells and suspension. General ownership inference, scalar replacement and scoped LLVM memory contracts remain design work. |
| Layout and link view | Cells, captures and suspension frames have shared C/C++ layout contracts. Mapped arguments alias parameter cells through property descriptors. Module namespaces read module-owned slots through native readers. Timer and process exports use live built-in cells. [#90](https://github.com/Rajaniraiyn/tsllvm/pull/90), [#92](https://github.com/Rajaniraiyn/tsllvm/pull/92), [#95](https://github.com/Rajaniraiyn/tsllvm/pull/95) | Package-level cached summaries and dependency-backed prototype ICs remain separate work. |
| Heap lifetime | The native heap uses address-stable `malloc` allocations. Most JS heap values live until process exit. Storage with explicit owners, such as completed ordinary async frames, has release paths. [Heap allocation](../runtime/tsllvm_rt.c#L207), [async frame lifetime](../runtime/async/tsllvm_async_frames.c#L14) | General layout-driven tracing and weak-edge processing remain open on main. Weak references and collections still retain targets. |
| Execution | The splitter lowers typed suspension to native frames and resume entries. Promise reactions and microtasks share their FIFO. Ordinary async await selects its own park adapter. Top-level await uses the same splitter and dispatcher, with evaluation order and cycle roots tracked by the module graph. [#40](https://github.com/Rajaniraiyn/tsllvm/pull/40), [#108](https://github.com/Rajaniraiyn/tsllvm/pull/108), [#222](https://github.com/Rajaniraiyn/tsllvm/pull/222), [#248](https://github.com/Rajaniraiyn/tsllvm/pull/248) | General private-frame embedding, provider-backed I/O, and workers remain open. |
| Dynamic source | AOT emits native code for supported static eval and dynamic constructors. Caller slots, strictness and sloppy declaration instantiation now span nested direct eval. Static indirect eval uses Script semantics. [#48](https://github.com/Rajaniraiyn/tsllvm/pull/48), [#69](https://github.com/Rajaniraiyn/tsllvm/pull/69), [#73](https://github.com/Rajaniraiyn/tsllvm/pull/73), [#77](https://github.com/Rajaniraiyn/tsllvm/pull/77), [#83](https://github.com/Rajaniraiyn/tsllvm/pull/83), [#84](https://github.com/Rajaniraiyn/tsllvm/pull/84), [#89](https://github.com/Rajaniraiyn/tsllvm/pull/89), [#93](https://github.com/Rajaniraiyn/tsllvm/pull/93), [#96](https://github.com/Rajaniraiyn/tsllvm/pull/96), [#99](https://github.com/Rajaniraiyn/tsllvm/pull/99) | Unbounded source needs a native runtime compiler with an environment and realm contract. Current runtime rejection on an unresolved intrinsic path is a coverage limit. |

### Design decisions to carry forward

- A nonextensible ordinary receiver's own nonconfigurable, nonwritable data
  property admits a monotonic value proof. One dominating snapshot can feed
  later reads through reentry without a versioned IC. Generic reads still run
  at each site on a miss. This is a better fit than a watchpoint for a fact
  that JS cannot reverse. [#45](https://github.com/Rajaniraiyn/tsllvm/pull/45),
  [#98](https://github.com/Rajaniraiyn/tsllvm/pull/98)
- Shared dispatch can use distinct physical queues to preserve Node
  admission rules. Native frame adapters select the delivery path at lowering
  time, with reactions shared below that choice. This removes unused code
  without changing queue placement. [#40](https://github.com/Rajaniraiyn/tsllvm/pull/40),
  [#108](https://github.com/Rajaniraiyn/tsllvm/pull/108)
- Whole-program pruning starts from generated program roots before LLVM
  internalization. It has separate controls for dispatch entries, realm
  bindings and prototype families. Iterator branding depends on iterator
  support even when binary data is pruned. [#78](https://github.com/Rajaniraiyn/tsllvm/pull/78),
  [#88](https://github.com/Rajaniraiyn/tsllvm/pull/88),
  [#97](https://github.com/Rajaniraiyn/tsllvm/pull/97)
- The precompiled Linux runtime and selective inlining make broad compare
  runs cheaper while default optimized applications still get whole-runtime
  bitcode. The fixed PR sample and daily full ratchet separate feedback
  latency from coverage. [#64](https://github.com/Rajaniraiyn/tsllvm/pull/64),
  [#65](https://github.com/Rajaniraiyn/tsllvm/pull/65),
  [#75](https://github.com/Rajaniraiyn/tsllvm/pull/75),
  [#87](https://github.com/Rajaniraiyn/tsllvm/pull/87),
  [#102](https://github.com/Rajaniraiyn/tsllvm/pull/102),
  [#104](https://github.com/Rajaniraiyn/tsllvm/pull/104)
- Path and stack selection now govern which CI jobs run. The compiler cache
  independently keys packages on build-input blobs and runner identity.
  The planner follows declared PR bases, so the coordinator still checks
  that the tested top contains every lower head, especially after a lower
  branch is pushed.
  [#118](https://github.com/Rajaniraiyn/tsllvm/pull/118),
  [stack ancestry review](https://github.com/Rajaniraiyn/tsllvm/pull/118#issuecomment-7283063521),
  [#128](https://github.com/Rajaniraiyn/tsllvm/pull/128)

### Previously filed issues

- Dynamic String `match`, `search` and `matchAll` and the RegExp constructor
  use the linked native matcher compiler on x86-64 and AArch64 Linux.
  Static links use the target's archive. Extend reachability to diagnose
  computed calls on unsupported targets and to prune the compiler from
  more closed programs.
  [#143](https://github.com/Rajaniraiyn/tsllvm/issues/143),
  [#241](https://github.com/Rajaniraiyn/tsllvm/pull/241),
  [#253](https://github.com/Rajaniraiyn/tsllvm/pull/253)
- An opaque call to the original eval or Function-family constructor can
  reach a runtime EvalError that represents a compiler limitation. Extend
  the existing target and source proofs through finite uses and reject
  unresolved dynamic-source calls at build time. Preserve actual host policy
  errors and eval's non-string identity path.
  [#146](https://github.com/Rajaniraiyn/tsllvm/issues/146)
- Console format validation depends on how the intrinsic was reached. A named
  `node:console` import can reject an object argument to the supported `%O`
  formatter. A direct call with an unresolved format has a source path to
  the fatal runtime branch for a numeric or JSON object substitution. Apply
  one format-argument analysis after resolving possible intrinsic targets.
  Keep live exports and replacement callables on their existing dispatch
  paths.
  [#184](https://github.com/Rajaniraiyn/tsllvm/issues/184)
- The static member gate rejects `localeCompare` before resolving the
  receiver. The same spelling can name an ordinary user method, a stored
  value or a replacement on String.prototype. Resolve the receiver and
  property first, and attach any unsupported Intl diagnostic to the
  original String intrinsic path.
  [#186](https://github.com/Rajaniraiyn/tsllvm/issues/186)

### Earlier PR review

At this snapshot, the non-draft PRs form complementary stacks for native
heap roots, source locations, static source recognition, async behavior,
shared runtime helpers, and CI. The adjacent designs use these boundaries.

- Literal member access and object-literal property definitions are separate
  syntax queries. The alias work uses the same member access query that the
  consolidation stack is extracting. There is a shared-file integration
  edge in `static_eval.rs`. [#136](https://github.com/Rajaniraiyn/tsllvm/pull/136),
  [#137](https://github.com/Rajaniraiyn/tsllvm/pull/137)
- The Reflect.apply specialization adds a guarded miss in the call lowering
  that the consolidation stack extracts. Use the checked-value call helper
  with the snapshotted method and receiver so the miss preserves the same
  source label and exception edge.
  [#183 review](https://github.com/Rajaniraiyn/tsllvm/pull/183#issuecomment-7283326857),
  [#189](https://github.com/Rajaniraiyn/tsllvm/pull/189)
- Native roots follow the layout contract. Logical stack records carry source
  positions and have no ownership role in the heap. [#122](https://github.com/Rajaniraiyn/tsllvm/pull/122),
  [#125](https://github.com/Rajaniraiyn/tsllvm/pull/125)
- Async disposal uses the existing Promise reaction dispatcher, while
  generator registration moves the existing resume methods under the shared
  manifest. Both touch async generator code and preserve its request queue
  as the execution owner. The disposal review recommends a scoped manifest
  entry inside lazy async iterator initialization so disposal keeps the same
  install mechanism and reachability boundary.
  [#112 review](https://github.com/Rajaniraiyn/tsllvm/pull/112#issuecomment-7282217096),
  [#139](https://github.com/Rajaniraiyn/tsllvm/pull/139)
- The full-run ratchet uses the tested revision's reports and can build on
  the merged CI planner and compiler cache.
  [#106](https://github.com/Rajaniraiyn/tsllvm/pull/106),
  [#115](https://github.com/Rajaniraiyn/tsllvm/pull/115)

- The hot-path stack uses guarded dense elements, ordinary own data slots,
  and checked argument loads. The GC stack reads the same object and
  capture layout to identify managed edges. The storage contracts remain
  compatible when fast paths keep exotic and accessor cases on their
  semantic paths. The benchmark PR adds comparable same-run controls.
  [#134](https://github.com/Rajaniraiyn/tsllvm/pull/134),
  [#138](https://github.com/Rajaniraiyn/tsllvm/pull/138),
  [#140](https://github.com/Rajaniraiyn/tsllvm/pull/140),
  [#141](https://github.com/Rajaniraiyn/tsllvm/pull/141),
  [#149](https://github.com/Rajaniraiyn/tsllvm/pull/149)
- The FFI memory slice registers native exports through the built-in
  module cells and uses existing binary backing storage. Borrowed backing
  must stay outside the collector's owned-byte accounting and release path.
  Native callback registrations need a traced edge to the boxed JS function
  for the registration lifetime, and reentry uses the typed root protocol.
  [#150](https://github.com/Rajaniraiyn/tsllvm/pull/150)
  [borrowed backing review](https://github.com/Rajaniraiyn/tsllvm/pull/177#issuecomment-7283323197),
  [callback roots review](https://github.com/Rajaniraiyn/tsllvm/pull/196#issuecomment-7283324805)
