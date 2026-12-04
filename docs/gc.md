# Native heap and collection

The compiler and runtime use a non-moving mark-sweep heap with typed roots
and layout-driven tracing. Eligible executables on x86-64 Linux, AArch64
Linux, and Apple Silicon macOS collect at host turn boundaries and at
certified function entries and allocating loops. A collection can traverse
suspended continuations through the objects and queues that own them.
Calls through unclassified native or JS frames still require coverage. Non-moving
allocation preserves the boxed ABI and addresses of captured cells and
frame interiors. The compiler can still promote local slots to SSA and
fuse private generator frames.
[Shared core](design/unified-core.md) · [Execution substrate](design/execution-substrate.md)

**Measured gap (2026-12-01):** because collection runs only at those points, allocation inside ordinary functions or between awaits never collects:

| Probe | tsllvm | Node |
|---|---|---|
| 3M small objects allocated in a function | 1.04 GB peak RSS | 60 MB |
| Splay | 307 MB | 142 MB |
| DeltaBlue ×100 | 143 MB | 71 MB |

Planned fixes:
- general safepoints ([roadmap 1.1](design/roadmap.md#phase-1-throughput-and-memory-the-measured-gaps))
- the native page layer (`tspal`) and purge policy (roadmap 1.8)
- the leak rules (roadmap 1.9)

Direction: [static-first memory management](design/memory.md) would replace this collector as the default if its measured gates pass, and keep it as a test oracle.

Evidence: [survey §1 and §7](../research/05-survey.md).

## Allocation audit

`mise run test:fd` snapshots Linux descriptors at idle and exit after
synchronous and asynchronous file operations. It also runs with a deliberately
open descriptor to verify both snapshots catch a leak. The heap FileCheck
probes exercise native ownership and sweep hooks, bound the dynamic shape
cache, and check native allocation charging.

| Storage | Allocation and release before the heap milestone |
| --- | --- |
| Ordinary objects and arrays | Boxed headers have process lifetime. Objects keep four slots inline. Growing out-of-line slots and dictionary storage leaves the replaced block allocated. Arrays release replaced element storage and release their dense storage when switching to sparse representation. |
| Strings | Flat strings allocate the header and UTF-16 units together. Concatenation can allocate a shared backing buffer and separate immutable prefix headers. Literal and native key caches retain their strings. Dynamic strings and their buffers have no last-use release. |
| Closures and cells | A function has a trailing copy or reference capture array. Mutable captures point to separately allocated address-stable cells. Neither has a general release path. |
| Generators and async frames | Synchronous and async generator objects contain their frame and trailing spill words. Completion leaves the owner allocated. A standalone async function frame is explicitly freed after settlement. Pending work and reactions can own a frame and need tracing through the dispatcher and Promise objects. |
| Shapes | A shape transition allocates a fixed record and inserts it in the process-wide shape table. Shape IDs stay stable for inline caches. Shape keys, including dynamic keys, remain reachable through these records. |
| Typed arrays | Views retain their buffer. Resizing replaces the buffer through realloc and transfer changes the owner of the bytes. The final backing store is never released. |
| BigInt | Small BigInts are immediate. A large BigInt embeds its limbs in one allocation. Arithmetic and conversion release scratch buffers, but large result values have process lifetime. |
| Map and Set | An ordered/hash table owns its buckets and entries. Rehash releases old buckets, deletion and clear release entries, and iterators track mutations. Abandoning the collection leaves its remaining storage allocated. The weak collection paths currently store targets and tokens without reclamation. |

### Native baseline

The NaN-box figures below are from [CI build 46438108526](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46438108526) at `203d660`, run at `-O2` on x86-64 Linux with Node 26.13.1 as the output oracle. A glibc interposer counted successful `malloc`, `calloc`, and `realloc` requests, and sampled `mallinfo2().uordblks + mallinfo2().hblkhd` on normal exit. Exit bytes are allocator bytes still in use, including allocator overhead and permanent caches. They do not represent the size of the reachable JS graph. Timing and file size come from uninstrumented executables, with seven fresh processes for each timing median.

| Workload | Allocation requests | Explicit frees | Exit bytes | Executable bytes | Median ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| bench/int32-loop | 0 | 0 | 0 | 48,792 | 19.5 |
| bench/class-layout | 200,800 | 0 | 28,923,072 | 360,544 | 109.7 |
| bench/generator-fused | 795 | 0 | 122,384 | 365,096 | 3.3 |
| bench/generator-resumed | 250,805 | 0 | 36,124,144 | 365,096 | 58.8 |
| bench/string-builder | 12,761 | 0 | 760,256 | 363,984 | 4.3 |
| bench/string-concat | 500,004 | 0 | 27,200,208 | 44,576 | 43.1 |
| bench/typed-array-counted | 1,310 | 0 | 8,588,800 | 457,952 | 7.9 |
| bench/bigint | 14,010 | 8,007 | 417,024 | 65,936 | 8.9 |
| bench/json | 181,765 | 40,000 | 14,664,096 | 581,416 | 28.9 |
| corpus/euclid | 13 | 0 | 656 | 49,264 | 2.9 |
| corpus/stream-checksum | 758 | 0 | 115,536 | 364,800 | 3.1 |
| corpus/octane-deltablue | 26,965 | 36 | 1,950,848 | 841,112 | 20.9 |
| corpus/console-wrapper | 921 | 2 | 141,312 | 380,744 | 3.1 |
| corpus/mini-test | 1,030 | 0 | 156,288 | 416,904 | 3.1 |

The measured JSC benchmarks issued the same allocation and free counts as NaN-box. The resumed versus fused generator pair shows why eliminating storage matters before tuning collection. The allocation-free integer loop is a link-time and startup control. Corpus compilation still stops on `process.argv` (options and minimist), `node:fs` (JSON5), dynamic RegExp patterns (Lodash), undeclared assignment (Richards), and `node:events` (event-listeners).

## Collector

Small allocations use lazy size-class pages. Larger allocations have individual spans. The allocator keeps the allocation frontiers with allocation and mark metadata outside the JS payload. Collection reuses dead slots and releases empty pages and dead large spans. Keep ordinary native scratch allocations on libc with explicit release. Account for owned auxiliary storage such as ArrayBuffer bytes in the collection budget, and release it with the owning object.

Page payloads and small slot strides preserve `max_align_t` alignment,
including reused slots. The allocator terminates on allocation failure.
On Linux x86-64 and AArch64, allocation misses and entry-loop heap polls use
Clang's `preserve_most` convention. The entry loop still publishes its live
managed references explicitly before collection.

Heap edges come from the shared slot and layout contract. In particular, a shape or dictionary describes named slots, an array contributes its present elements only in the tagged representation, and frames contribute initialized live spills. Distinguish boxed values, raw managed and interior pointers, and non-pointer scalars. An opaque native code pointer and a double never provide heap edges. Audit pointer-bearing buffers and callbacks that can reenter JS before enabling reclamation. Use an explicit mark worklist so a long chain or a cycle cannot exhaust the C stack. [Layout ABI PR](https://github.com/Rajaniraiyn/tsllvm/pull/95)

| Native roots | Cost and constraints |
| --- | --- |
| Conservative stack and saved registers | No per-frame bookkeeping on supported ABIs. Requires a bounded stack walk, a register-spill contract, and validation against actual heap allocations. Interior addresses must resolve to their owner. Stale words may retain objects. |
| Explicit shadow stack | Portable and exact for published slots, including boxed values. Useful at native reentry and for values the optimizer can otherwise hide from a conservative scan. Generated stores at allocation safepoints have a cost proportional to live roots. |
| LLVM stack maps and statepoints | Require target-specific stack-map decoding and late liveness integration. Statepoints also need real managed pointer operands and derived-pointer bookkeeping. The non-moving heap needs reachability only. Revisit late precise maps if conservative retention or explicit root stores dominate. |

Start with conservative native frames on verified platform ABIs and explicit root ranges for compiler or runtime values whose representation would otherwise hide them. Keep module storage, installed intrinsics, the pending exception, queued work, and host-owned callbacks as explicit roots. A suspended frame is reached through its owner. Treat any helper that can allocate or reenter as a safepoint and verify liveness through optimized native code before enabling sweep. Keep eligibility and collection entry cold. Retain no heap or collector code in executables that provably never allocate. [Verified LLVM findings](../research/verified/11-llvm-mlir.md#3-statepoints--rs4gc-gcroot-and-shadow-stack)

The native visitor walks the active Linux stack on x86-64 and AArch64, including register saves forced by the ABI-specific clobber list. It uses a sorted page index built at the start of the walk and resolves interior candidates to their slot bases. Allocation performs no index maintenance. The visitor reports failure outside the supported ABIs or when the active stack falls outside the thread's bounds. A successful walk only covers references represented as recognizable words at the native call boundary. Allocating or reentrant call sites that can hide live references in optimized representations still need explicit publication before reclamation can be enabled. [System V AMD64 ABI](https://gitlab.com/x86-psABIs/x86-64-ABI/-/blob/master/x86-64-ABI/low-level-sys-info.tex) · [AAPCS64](https://github.com/ARM-software/abi-aa/blob/main/aapcs64/aapcs64.rst)

On supported collection targets the compiler exports a root table for native module storage. It classifies module slots and BigInt literal caches as boxed roots and string literal caches as raw roots. Inline caches for property lookup only contain scalar shape and slot indices. The runtime walks the table only during collection or a diagnostic root walk. Whole-runtime linking removes the table when the executable cannot reach a visitor.

Runtime roots include installed realm identities, materialized intrinsic caches, built-in module cells and the registered symbol table. Each Test262 realm already lives for the isolate lifetime. The visitor uses the shared realm field declarations to see both primary and secondary storage and also walks lexical bindings and intrinsic caches. Native literal keys and well-known symbols have stable addresses in the executable's static data. They need neither heap allocation nor tracing. Host queues and suspended continuations still require separate ownership traversal.

Host singleton roots retain the original and replacement performance values
and the symbol used to validate performance clock receivers.

Generator frame allocation carries immutable edge kinds from the suspension
pass's spill types. Spill words start at zero and the marker skips scalar
words and completed frames. An async generator owns its pending request
records, values and promises. The request records count toward the native
allocation budget and are freed on settlement or sweep. Reactions and
queued jobs must publish their suspended owners before normal allocation
can trigger collection.

The dispatcher exposes ready job payloads, pending rejection notifications, listeners, and both timer admission lists. An immediate batch and listener snapshot are rooted while detached for delivery. Each job kind identifies its layout in the shared ready store. Finalization jobs retain their existing weak edge to the registry. Pending and ready Promise reactions use the same intrusive job queue and tracer. Settlement takes reactions from the pending queue in order and transfers them to the microtask queue. Reclaiming a pending Promise releases its abandoned native reaction records and any continuations they exclusively own.

The marker stores one side byte per allocation for its physical layout and mark bit. It walks strings and shared string backing, cells, ordinary properties, present tagged array elements, closure captures, shape keys, accessors and class state. Property traversal uses the same field and descriptor flags as runtime loads. Property owners interpret their slot and dictionary buffers. Typed-array and DataView objects trace their ArrayBuffer, which releases the bytes it still owns at sweep. An opaque allocation contributes a coverage count, and marks are cleared after a diagnostic walk. Reclamation requires coverage of native roots, static and dispatcher roots, and all reachable layouts. The marker reports arena bytes and separately counts external ArrayBuffer, array and class storage.

The mark walk prefetches an already queued payload eight entries ahead when
the worklist is deep enough. It still processes entries in discovery order
and completes each round of ephemeron tracing before starting the next.

Live objects and class layout predictions own their shape descriptors. A
descriptor traces its keys. Transition lists and the shape table reference
descriptors weakly. Sweep unlinks dead transitions before reclaiming
descriptors and their keys. A table slot can then serve a new shape with a
new generation in its ID. Inline caches compare the complete ID, which
stays stable for each live shape. A slot with an exhausted generation
retires. The existing dictionary layout handles a property update if the
table has no slot for a new shape.

Sweep releases empty pages and dead large spans, and links reclaimed small slots through the dead payload. After a sweep that frees at least one span, glibc builds call `malloc_trim(0)` to let the allocator return free pages to the OS. Allocation checks reusable slots only when its current page is exhausted. Diagnostic walks and sweep use the same root-marking entry. A diagnostic walk can also visit the conservative native stack, while the sweep caller must publish live roots explicitly. The first opaque allocation records that the heap is ineligible for sweep. Opaque slots cannot be reclaimed, so checking this state at a safepoint takes constant time. The isolated allocator stress probe invokes the explicit entry before every allocation with a fully published root set.

On supported targets, executables collect between host turns after native
callbacks and their checkpoints return. The program's root table certifies
the generated root ABI. Host turn boundaries have no active JS continuation
on the native stack.

The generated program entry can poll at an allocating natural loop header.
The compiler also polls at allocating function entries and loop headers
when it sees every incoming call and can publish the caller's live roots
across each call. A loop or function allocates if it contains an
allocating operation, a call to an unknown callee, string concatenation or
conversion, or a direct call to a function that allocates. Module bodies
and their generated loaders are closed, so a loop in module code can poll.
A per-iteration binding cell carried by a loop block argument is published
as a raw root. Coverage must hold transitively through the call graph.
MLIR liveness supplies boxed SSA values, local binding contents and known
raw owners. The caller publishes only values live across the call and
removes them when the call returns, including a return carrying an
exception sentinel. A live local slot can be copied only if the callee
cannot write to it through an alias. Unknown live address representations
exclude the site. The compiler retains dispatcher tracing only when the
program can admit host jobs.

The Promise dispatcher publishes an ordinary async frame and its result
Promise while admitting an await reaction. The generated resume checks
that publication before polling at its entry and allocating loop headers.
The synchronous prefix of an async function can run under an arbitrary
caller, so it has no such publication.

Certified calls to the original synchronous generator methods publish
their live caller roots and the generator owner. The runtime checks the
actual callee and receiver before authorizing the frame to poll. The
dispatcher certifies an async generator when delivering its await
reaction and keeps its receiver and queued requests reachable during the
resume. Other indirect calls and native callbacks still need active-frame
coverage before they can poll.

Native FFI libraries use the ordinary accessor layout and a library layout
that traces the path, cached symbols and function wrappers. A callable
wrapper holds its library, and a registered callback stays live through the
library's native resource record. The resource owns the dynamic loader
reference and callback trampolines. Its bytes and callback allocation bytes
count toward the heap budget. Linked symbols have executable lifetime, so
linked libraries allocate a native resource record only when registering a
callback.

Explicit close invalidates the wrapper and releases its resources
synchronously. Sweep detaches unreachable resources and releases them after
the arena and mark worklist are stable, since the platform loader can run
native destructors. Detaching a resource disables its callbacks before any
managed referent is reclaimed. A raw address is a scalar. Users of borrowed
foreign views and exported addresses keep the corresponding native storage
valid for the duration of use. [Node library ownership and callback lifetime](https://nodejs.org/download/release/v26.13.1/docs/api/ffi.html#libraryclose) · [Node DynamicLibrary destructor](https://github.com/nodejs/node/blob/v26.13.1/src/node_ffi.cc#L57-L111)

Page growth and owned binary, array, class, collection and Promise delivery storage contribute to the next collection interval. Collection starts with an 8 MiB allocation budget. After each collection, the new budget is twice the sum of retained heap slots and tracked native storage, with an 8 MiB floor. Native reactions and their exclusively owned delivery records charge allocation once. The marker counts them through the pending Promise or the ready queue, whichever owns them at the safepoint. A borrowed module record or a separately managed target uses its own lifetime. Ordered tables charge new entries and bucket growth, and registries charge new cells. The marker counts reachable table buffers and registry cells before weak entries are cleared. Set `TSLLVM_GC_STRESS=1` to collect at every eligible boundary, `TSLLVM_DISABLE_GC=1` to disable this scheduling, and `TSLLVM_GC_STATS=1` to report collections, arena and live bytes, pause time and peak RSS. In an executable that allocates, the report adds a `detail` line (collection enabled, root table present, opaque allocations, pages, arena bytes, polls that collected, host boundary checks, current debt) and slot bytes by layout id: every occupied slot, then the slots reachable from published roots at exit. No collecting polls with a peak arena far above live bytes means no safepoint ran while the program allocated; occupied bytes far above reachable bytes mean something outside the roots retains storage.

NaN-box scanning has to accept the heap tags and decode the low 48 bits while excluding small BigInts and immediates. Both encodings also use raw pointers in specialized slots. JSC's boxed references are raw addresses in the pointer range. Its low immediates, small BigInts, and offset doubles are excluded by the layout. For conservative words, heap membership is the authority after decoding. Never dereference a candidate based on tag bits or address range alone.

The collection threshold grows with the bytes that survive collection, with a minimum interval to amortize initialization. Scheduled stress collects at every eligible poll. The isolated allocator probe can collect before every allocation with its complete root set. Track requested and live bytes, collection count and pause time, and compare a long-running allocation loop against a memory ceiling. Measure allocator throughput and binary size in both encodings, including the allocation-free control. Use layout and escape proofs to omit private allocations and root stores whenever identity, aliasing, suspension, and reentry cannot expose them.

### Collection measurements

`mise run test:gc-rss` runs the host-turn, synchronous loop, and Map workloads
at 1× and 10× their original lengths. It checks both value encodings against Node
and keeps the existing 80 MiB RSS and 32 MiB arena ceilings. The 10× workload
can use up to 8 MiB more peak RSS than its 1× counterpart, allowing one minimum
collection interval of variation.

`mise run difftest:asan` rebuilds Linux runtime bitcode with AddressSanitizer
and `-fsanitize=bounds`, including checks against `__counted_by` fields. It
enables LeakSanitizer during e2e. Each managed object gets an individually
allocated payload. The exit handler releases heap-owned storage through the
same sweep hooks used during collection. The CI job uses two shards and links
the instrumented runtime into programs built at `-O1`. ASan's global
instrumentation and fake stacks are disabled to preserve demand linking and
conservative stack scanning.

The O2 Linux measurements below come from stack head `36ec9207` before rebasing onto the native FFI merge. Each timing is the median of three fresh processes on one runner. The switch changes collection scheduling in the same executable. Both workloads matched Node byte for byte. [CI compatibility job](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46455698692/job/141981428716)

| Encoding | Host workload bytes | Allocation-free executable bytes | Median host ms, GC enabled | Median host ms, GC disabled |
| --- | ---: | ---: | ---: | ---: |
| NaN-box | 751,360 | 46,688 | 71.99 | 81.52 |
| JSC | 730,952 | 46,656 | 71.68 | 81.62 |

The host workload collected 43 times with its normal threshold and 129 times under host stress. The synchronous loop collected 72 times. Both encodings reported peak RSS of 16,996 KiB on both workloads. The default host run reserved at most 932,123 arena bytes, and the synchronous loop reserved at most 550,596 arena bytes. A separate local run of the pre-collector compiler used 149,024 KiB peak RSS for that synchronous loop.

## Weak references

Use a fixed point for ephemerons. A reachable WeakMap contributes a value only after its key is marked. WeakSet members, WeakRef targets, and registry targets and unregister tokens add no strong edges. A reachable registry keeps its holdings and callback alive. Clear dead weak entries before reclaiming storage. WeakRef construction and successful dereference retain the target until the existing host checkpoint clears kept objects. Submit finalization work to the same dispatcher as the rest of the runtime, under a cleanup admission class. Cleanup runs outside collection, takes the applicable registry cells before invoking JS, and follows the host's callback failure and process-liveness rules. Test deterministic observations against Node and test collection-driven observations with controlled GC and the spec's allowed outcomes. [ECMAScript weak-reference processing](https://tc39.es/ecma262/2026/multipage/executable-code-and-execution-contexts.html)

The explicit collector walks strong collections, computes the ephemeron fixed point, then clears weak entries before reclaiming their referents. Dead collection iterators detach from intrusive table cursor lists in a separate pass before any table or iterator can be freed. Kept objects are deduplicated by identity and clear after the host microtask checkpoint. [Node task queue](https://github.com/nodejs/node/blob/v26.13.1/src/node_task_queue.cc)

Cleared registrations queue foreground work on the existing dispatcher. The queue is weak with respect to registries and does not count as a referenced timer. A job takes a cell off the registry before invoking its callback, with both the registry and in-flight holdings explicitly rooted across reentry. Unregister still removes any waiting cell for the token. The dispatcher admits cleanup outside GC and runs the ordinary callback checkpoint afterwards. [Node foreground tasks](https://github.com/nodejs/node/blob/v26.13.1/src/node_platform.cc#L495-L513) · [V8 cleanup task](https://github.com/nodejs/node/blob/v26.13.1/deps/v8/src/heap/finalization-registry-cleanup-task.cc)

Atomics wait lists retain pending Promises and hold shared backing-store
identities weakly. Collection clears dead identities before reuse. Finite
waits can still resolve with `"timed-out"`, and an indefinite wait with a
collected backing store releases its wait-list record.

CI reports deltas for the four weak built-in directories separately. The isolated collector probes cover reclamation directly. Test262 cases that explicitly invoke `$262.gc` still need the harness hook and root publication at general call sites. [Test262 host functions](https://github.com/tc39/test262/blob/4e4505c343d64b3c25da2338f2594504b0728594/INTERPRETING.md#host-defined-functions)
