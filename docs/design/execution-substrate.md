# Unified native execution substrate

Use typed, one-shot resumptions in the compiler and stackless native frames for suspensions that survive optimization. Resolve handlers and producer–consumer relationships while the code is still in MLIR. In residual cases, dispatch ready native entries in one scheduling domain per isolate. JS supplies the eligibility rules for those entries. Timers and OS adapters supply events to the same dispatcher. Synchronous code keeps its ordinary call and branch ABI. An executable that cannot suspend or register host work should link out the scheduler.

This replaces the scheduling implementation in [async-lowering.md §2](async-lowering.md#2-node-host-scheduler) and the order of work in §5. Keep its Promise algorithms, Node ordering and diagnostic evidence, and custom MLIR splitting decision. The ordering rules in this document are for the pinned Node v26.13.1 oracle. Read-only shallow scratch checkouts supplied the source references, including Node at [e9c277643b02](https://github.com/nodejs/node/tree/e9c277643b0249c50f6e6de5413be8a88ea11b6a). The choices follow the project's [engineering principles](../principles.md).

## Implementation on main

The frontend emits typed suspension and the C++ splitter computes values
live across resume edges. Lowering emits frame layouts and native resume
entries. The synchronous sentinel/TLS ABI stays at native call boundaries.
Ordinary async park and async-generator park select different frame adapters
at lowering time. Both attach through the same Promise reaction machinery.
[#40](https://github.com/Rajaniraiyn/tsllvm/pull/40),
[#92](https://github.com/Rajaniraiyn/tsllvm/pull/92),
[#108](https://github.com/Rajaniraiyn/tsllvm/pull/108)

One owner controls admission. Microtasks, next ticks, finalization jobs,
and the Linux blocking-worker adapter reuse the same intrusive FIFO
operations. Workers move the same link from a waiting queue to a completed
queue under their mutex. The owner detaches completed batches and admits
each entry at the existing checkpoint. Timer and immediate state remains
in the host adapter. Sharing a ready store is an optional storage
optimization, subject to measured cost and the existing batch rules.
[Dispatcher](../../runtime/core/tsllvm_dispatch.c),
[Host scheduler](../../runtime/async/tsllvm_async_host.c),
[Timers](../../runtime/async/tsllvm_timers.c)

Pending rejection reports use an ordered queue with a direct cancellation
handle on the Promise. At the rejection checkpoint the dispatcher switches
to an empty queue so listeners can cancel new reports without changing the
batch being delivered. The collector traces both queues through delivery.

The timer adapter indexes a timeout by numeric ID when its handle converts
to a primitive. The index uses the shared collection storage and tracing
helpers. Timer admission still follows the deadline heap and its delay groups.

`AsyncIterator.prototype[Symbol.asyncDispose]` looks up and calls `return`
synchronously. It delivers the outcome through the shared Promise reaction
dispatcher. Node v26.13.1 supplies a single explicit `undefined` argument.
Preserve that call shape for the pinned oracle because `arguments.length`
can observe it. [V8 iterator builtin](https://github.com/nodejs/node/blob/e9c277643b0249c50f6e6de5413be8a88ea11b6a/deps/v8/src/builtins/iterator.tq) · [ECMA-262 async disposal](https://tc39.es/ecma262/multipage/control-abstraction-objects.html#sec-%asynciteratorprototype%-%symbol.asyncdispose%)

Top-level await uses the same splitter. Native module evaluation records
track cycle roots and pending async dependencies. Lexical `await using`
and disposal at loop exits reuse finalizer completions and Promise
reactions. The dispatcher exposes suspended owners and queued payloads
as heap edges and admits finalization cleanup at foreground boundaries.
[#222](https://github.com/Rajaniraiyn/tsllvm/pull/222),
[#389](https://github.com/Rajaniraiyn/tsllvm/pull/389),
[#391](https://github.com/Rajaniraiyn/tsllvm/pull/391),
[Native heap](../gc.md)

Source spans survive through located `dyn` operations to native DWARF when
requested. `dyn.stack_site` lowers to a private read-only record for an
ordinary logical frame, with an optional UTF-16 column. The native
formatter can turn one record into a frame string. Fatal primitive throw
excerpts already travel through the synchronous exception ABI. Capturing
logical call scopes at Error creation, asynchronous ancestry and lazy
JS stack display still need front-end and runtime integration.
[#100](https://github.com/Rajaniraiyn/tsllvm/pull/100),
[#105](https://github.com/Rajaniraiyn/tsllvm/pull/105),
[#122](https://github.com/Rajaniraiyn/tsllvm/pull/122),
[#513](https://github.com/Rajaniraiyn/tsllvm/issues/513)

## 1. What is observable

Define the observable trace for a fixed program, host configuration, and external input history. It includes values and identities returned to JS, mutations visible to later JS, calls to user code (including getters, proxies, hooks and synchronous reentry), I/O and other effects outside the process, errors and diagnostics, and exit status. Reading a clock or other host state is an input observation at a particular point in the trace. Async identities, resource types, context, and logical stacks are observable where APIs expose them. Native addresses, allocator traffic, queue layout, and the number of indirect branches are implementation choices unless surfaced by such an API. Node's elapsed-time and OS races admit multiple traces. Preserve defined ordering and the pinned oracle's reproducible choices conditional on readiness, clock samples, and module mode. A faster executable can reach a deadline or external event at a different time. Compare those races against their constraints, with controlled inputs wherever possible.

| Surface | Order and state to preserve |
| --- | --- |
| Synchronous execution | Run the function prefix, coercions, property accesses, Promise executors, listener calls, and cleanup in language order. A plain call or return does not admit unrelated jobs. Reentrant calls can themselves observe intermediate state. EventEmitter invokes listeners synchronously in registration order, subject to prepend and the listener set for that emission. A nested emission can see changes made during the outer one. Preserve receiver, arguments, once removal before invocation, meta-events, error monitor and unhandled `error`, and `captureRejections` including its then lookup and deferred error path. [Node lib/events.js:356–396, 489–543, 545–616, 628–728](https://github.com/nodejs/node/blob/e9c277643b0249c50f6e6de5413be8a88ea11b6a/lib/events.js#L356-L728) |
| Promise jobs | ECMA-262 requires jobs scheduled via HostEnqueuePromiseJob to run in enqueue order. Node interleaves them with `queueMicrotask` in that same order. Preserve exactly where settlement enqueues reactions, thenable getter versus thenable invocation, adoption jobs, and reaction-generated work. `await` can throw synchronously during setup and defers its successful resumption even on a scalar. Calling a known async function still executes its prefix at the call site. A closed-world rewrite may erase the physical job only under the proof below. [ECMA-262 HostEnqueuePromiseJob](https://tc39.es/ecma262/2026/multipage/executable-code-and-execution-contexts.html#sec-hostenqueuepromisejob), [async design §1](async-lowering.md#1-source-baseline-and-behavior) |
| Tick and checkpoint | At a normal outer callback boundary, drain next ticks to exhaustion first if ticks are pending. Drain jobs to exhaustion, including jobs added by jobs. A tick queued by a job waits until that drain ends. Repeat ticks and jobs before processing rejection reports. A timer/immediate batch checkpoint has a different fast-entry condition from a native callback exit, and a nested native callback scope can suppress its own checkpoint. CommonJS startup uses the outer boundary. ESM startup runs inside the job drain and can therefore see its jobs before its ticks. [Node src/api/callback.cc:138–212](https://github.com/nodejs/node/blob/e9c277643b0249c50f6e6de5413be8a88ea11b6a/src/api/callback.cc#L138-L212), [Node lib/internal/process/task_queues.js:60–109](https://github.com/nodejs/node/blob/e9c277643b0249c50f6e6de5413be8a88ea11b6a/lib/internal/process/task_queues.js#L60-L109), [Node process.md:3037–3072](https://github.com/nodejs/node/blob/e9c277643b0249c50f6e6de5413be8a88ea11b6a/doc/api/process.md#L3037-L3072) |
| Timers, immediates, and I/O | Preserve deadline eligibility, callback order within timer groups, the time sample and ordering of groups, immediate batch boundaries, per-resource ordering (for example, stream data before end), and each callback scope's checkpoint. A callback can cancel another already eligible callback within that checkpoint. An immediate registered in a controlled I/O callback precedes a minimum-delay timer registered there. A top-level timeout/immediate pair can race. Independent I/O completion order can depend on OS readiness and provider batching. A per-adapter contract must specify which ready completions share a batch, which admit ticks/jobs, and what precedes checks, close notifications and due timers. Preserve socket, stream and close state transitions even if the kernel delivers them differently. [Node lib/internal/timers.js:426–447, 507–722](https://github.com/nodejs/node/blob/e9c277643b0249c50f6e6de5413be8a88ea11b6a/lib/internal/timers.js#L426-L722), [Unix oracle host admissions:427–483](https://github.com/nodejs/node/blob/e9c277643b0249c50f6e6de5413be8a88ea11b6a/deps/uv/src/unix/core.c#L427-L483), [Windows oracle host admissions:701–757](https://github.com/nodejs/node/blob/e9c277643b0249c50f6e6de5413be8a88ea11b6a/deps/uv/src/win/core.c#L701-L757) |
| Rejections, errors, and exit | Record rejection at settlement and handling at attachment. A handler installed before delivery can suppress the report. Late handling can emit a separate event carrying the original Promise. Preserve report order, reentrant listener effects, warning IDs, fatal mode and status. An exception escaping a plain host callback follows the uncaught path. A throwing reaction can reject its result capability instead. Natural quiescence runs `beforeExit` and reevaluates liveness, with separate stalled top-level-await and final-exit semantics. Explicit exit terminates from its own exit path. [Node lib/internal/process/promises.js:158–218, 225–416](https://github.com/nodejs/node/blob/e9c277643b0249c50f6e6de5413be8a88ea11b6a/lib/internal/process/promises.js#L158-L416), [async design §2](async-lowering.md#2-node-host-scheduler) |
| Pull and control flow | Iterator acquisition, cached `next`, result getters, and close edges have specified order and failure precedence. Generator `next`, `throw`, and `return` observe the suspended state. `yield*` forwards the protocol and can invoke user code. Async generators admit a FIFO of requests and produce a separate Promise per call, including on their completed path. `for-in` has its own enumeration rules for key order, prototypes, duplicates, deletions and proxy traps. Ordinary loops and recursion obey their existing abrupt completions, closure captures, and observable stack behavior. [ECMA-262 control abstraction](https://tc39.es/ecma262/2026/multipage/control-abstraction-objects.html), [ECMA-262 for-in/of](https://tc39.es/ecma262/2026/multipage/ecmascript-language-statements-and-declarations.html#sec-for-in-and-for-of-statements) |

A scratch probe with `mise exec -- node` on 26.13.1 combined an async prefix, two synchronous emits where the first listener removed the second, a job that scheduled a tick, early and late rejection handling, and an I/O callback. Its required prefix was `prefix → caller → first → second → first → tick → resume → job → early caught → nested tick → reported → io → immediate → late caught → handled`. The late-handler events carried the original Promise. The nested immediate and timer both followed that prefix. A separate ESM startup probe with one tick and one job printed `job → tick`.

The Node performance clock records a wall-clock and monotonic origin at
native entry when the realm binding or module is reachable. Each
`performance.now()` samples the monotonic clock at the call site. Both
clock operations execute synchronously in the calling activation.

### When a job can disappear

Model each admitted JS entry as a run-to-completion segment, including synchronous reentry, ending at a policy boundary or by returning a result to its synchronous caller. A suspended activation gives the handler a continuation and returns control at the point required by the source. The reference semantics adds causal edges from registration to execution, from settlement to reaction, from request to response, and along each ordered admission class or batch. A physical ready record implements edges the compiler cannot encode directly. Pending subscriptions and timers are eligibility state. They do not need ready records until they can run.

A reference state is `(store, running, suspended, ready, registrations, policy, liveness)`. Its transitions are synchronous steps, suspension, publication, admission, cancellation and exit. A suspension consumes the running activation and issues a fresh token. Publication makes that token ready once, with its delivery completion. Admission requires the current policy to select that ready entry. It consumes the token and restores its activation. Synchronous yield can transfer directly to the driver and park the token for the driver's next request. Callback registrations that repeat publish distinct entries from one persistent registration. External stimuli enter through registration state. They cannot directly change the running JS activation. Transitions label externally visible effects, and ordinary internal transfers have an empty label.

The safe rewrite is a stuttering simulation: at each observable boundary match visible state and ordered trace, then relate each reference continuation to a compiled entry, implicit edge, or proven invisible completed segment. Retain relative enqueue order and eligibility when an observer could distinguish two entries. For deletion or coalescing, prove that the skipped steps are private and finite, and that all crossed steps either execute in their original order or commute, including their effects on what else can be admitted. Preserve progress, failure and starvation behavior. A timer, external completion, observable enqueue, hook, weak-reference lifetime boundary or unknown call must stay in the proof even if no ordinary object escapes. Treat unknown effects as noncommuting. Initially prove an empty competing frontier across a whole region instead of attempting general commutativity or proving termination of arbitrary loops.

Compute summaries over the static module and call graph to a fixed point, including recursive SCCs. Summaries cover mutable and escaped roots, settlement and enqueue classes, host registration and liveness, synchronous reentry, throws, instrumentation and clock/shared-memory/FFI access. Propagate possible pending work across returns and checkpoints, including startup work and work from callers or siblings. A known callee, an immediate settlement, a nonescaping result, or a singleton ready entry at a single point is insufficient in isolation. Bound analysis by merging to unknown on opaque imports, indirect calls, exported or escaped state, or unresolved native effects. With separate compilation the generic path uses the same native ABI. Cache imported proofs with the assumptions they consumed.

- A private, finite chain of scalar awaits can become straight-line code *at its proven admission point* when there are no competing entries, host observations, or hooks and no external wait. Preserve the caller's post-call synchronous suffix before moving into that chain. Keep that suffix and the chain as separate native blocks if merging them would change effects. `async function f(){ await 0; log("resume") } f(); log("caller")` still logs `caller` first.
- An immediately awaited, known async callee can use a direct prefix call and an inline result cell when its Promise identity is private. If a sibling job can interleave, keep distinct enqueue positions for the callee and caller and for each required adoption or reaction. A singleton successor at a checkpoint can occupy an inline slot, even if dispatch still has to wait for that checkpoint.
- A known producer and exclusive consumer can fuse (for example, a generator and its `for-of` loop) when demand, close behavior, reentrant mutation, and object visibility are accounted for. Abandoned work cannot start earlier merely because its producer is known. A thenable getter or an EventEmitter listener may enqueue arbitrary work, so an unproved call invalidates the empty-frontier proof.

## 2. Control model and precedents

Represent a resumption as a typed token for a program point plus the live state at that point. The token is affine. A handler can consume it once or retire it under the source protocol. Each subsequent suspension issues a fresh token, so one iterator object can resume many times. A Promise can have many reactions, each with its own continuation. There is no resumption that copies a suspended JS activation. An abortive effect transfers an abrupt completion to the nearest applicable language handler. A resumable effect delivers a typed request to a known delimiter or explicit capability. The handler may invoke a native successor directly, publish the successor for later admission, or abandon it where the protocol permits. Use tagged completions carrying normal, throw, return, break or continue, and a target and payload where needed. Model yield and await as control transfers whose eventual input is a completion. Cancellation is an operation on the relevant request or subscription. In JS, cancelling a timer retires its registration, `AbortSignal` can lead an API to reject or call a listener, and generator `return` injects a completion that can run finally and even suspend again. Dropping an unreachable generator does not run its JS finalizer.

This is a restricted, capability-passing effect model at the IR level with selective CPS at suspension sites. Use lexical successors for language handlers and explicit capabilities for dynamic recipients. A handler's policy determines delivery and ownership. A generator hands off to its current driver, a Promise attaches to a state cell, an emitter calls a synchronous listener snapshot, and a timer registers a future callback. Emitting an event or registering a timer need not capture a resumption at all. Python and Ruby can supply their own iteration, exceptions and cancellation semantics using the same frame split and publication ABI. A frontend that suspends through arbitrary native callees, such as a Lua implementation with a yieldable call chain, needs a transitive suspendable calling convention or an optional stack-switching boundary. Keep that choice out of the JS ABI.

| Precedent | Evidence and decision |
| --- | --- |
| OCaml 5 and WasmFX | OCaml's one-shot continuations detach a fiber stack and consume the token on resume. This handles suspension through existing calls with debugger/unwinder support. The PLDI 2021 evaluation reports a mean 1% overhead on code without effects and, for its tree-generator benchmark, 2.76× the time of a specialized hand-written CPS version. WasmFX gives typed one-shot continuations and direct stack switching, with a prototype comparison against Asyncify and hand implementations. These are good designs where the stack itself is the continuation. JS has explicit suspension sites and can spill just live values. Neither result measures the cost of JS jobs. [OCaml fiber.c:618–653](https://github.com/ocaml/ocaml/blob/1ccb919e35f8378834060c503ae953897fe0fb7f/runtime/fiber.c#L618-L653), [Retrofitting Effect Handlers onto OCaml, evaluation](https://anil.recoil.org/papers/2021-pldi-retroeff.pdf), [Continuing WebAssembly with Effect Handlers §§3, 5.1](https://arxiv.org/abs/2308.08347), [Iris-WasmFX, PLDI 2026, coroutine and generator case studies](https://doi.org/10.1145/3808271) |
| Koka, Effekt, and lexical handlers | Evidence passing replaces handler search with indexed evidence under known effect rows. Tail-resumptive handlers can execute in place when the operation requires no suspension. Koka's evaluation reports a 10× benefit from that optimization on its counter benchmarks. Schuster et al. use lexical capabilities and iterated CPS and identify a subset admitting handler elimination. Effekt's region/evidence work reports about 2.1× speedup over OCaml on its push-iterator benchmark, and also reports CPS overhead on early exceptions relative to native exceptions. Use those ideas to resolve explicit capabilities, keep abortive edges in the CFG, and specialize synchronous push. JS method lookup and async observability still need their own proofs. Multiple-resumption optimizations such as Lexa's virtualized continuations solve a broader problem than JS suspension requires. [Generalized Evidence Passing §§2.6, 4/Fig. 6](https://www.microsoft.com/en-us/research/wp-content/uploads/2021/08/genev-icfp21.pdf), [Compiling Effect Handlers in Capability-Passing Style §§3–5](https://pl.cs.uni-tuebingen.de/publications/schuster20capability.pdf), [From Capabilities to Regions §4.2](https://pl.cs.uni-tuebingen.de/publications/mueller23capabilities-preprint.pdf), [Virtualizing Continuations, PLDI 2026](https://doi.org/10.1145/3808289) |
| Rust futures and C++20 coroutines | Rust MIR stores locals live through suspension and emits state-specific resume/drop code. A future can be embedded without a separate allocation. Poll and Waker suit demand-driven execution with wake coalescing. JS async calls are eager and Promise jobs can carry distinct observable order, so use typed completion delivery; polling belongs in adapters for readiness-driven resources. LLVM's C++20-style switched resume provides well-supported heap frames and resume/destroy entries. LLVM 23 allocation elision has coroutine/inlining/attribute constraints and cannot prove JS identity or job elimination. Use switched resume as the comparable baseline. [Rust coroutine.rs:1–49](https://github.com/rust-lang/rust/blob/4d91de4e48198da2e33413efdcd9cd2cc0c46688/compiler/rustc_mir_transform/src/coroutine.rs#L1-L49), [Rust Future::poll:13–77](https://github.com/rust-lang/rust/blob/4d91de4e48198da2e33413efdcd9cd2cc0c46688/library/core/src/future/future.rs#L13-L77), [LLVM report §5](../../research/verified/11-llvm-mlir.md#5-coroutines) |
| Swift, Kotlin, and Zig | Swift's async context holds a parent context and continuation; actor executors choose where an isolated job runs. Kotlin lowers colored calls to CPS and state machines and trampolines completion on the JVM. Its coroutine library adds structured cancellation. These support reusing caller storage and explicit continuation dispatch. JS Promise ownership still follows alias and host liveness rules, including detached work. Zig 0.16's explicit `Io` interface separates policy from OS strategy. Its experimental evented path uses stack switching, with a prototype 60 MiB stack allocation size parameter in its ring backend. That parameter is neither resident memory nor representative of tuned stackful runtimes. [Swift Task.h:752–773](https://github.com/swiftlang/swift/blob/f79ab15f11ffea6cad859da22b17da6cd9252167/include/swift/ABI/Task.h#L752-L773), [Swift structured concurrency](https://github.com/swiftlang/swift-evolution/blob/main/proposals/0304-structured-concurrency.md), [Kotlin specification](https://kotlinlang.org/spec/asynchronous-programming-with-coroutines.html), [Kotlin ContinuationImpl.kt:20–53](https://github.com/JetBrains/kotlin/blob/5dd9cea66ee526f0251c9b1d2543229202622f6b/libraries/stdlib/jvm/src/kotlin/coroutines/jvm/internal/ContinuationImpl.kt#L20-L53), [Kotlin CoroutineScope](https://kotlinlang.org/api/kotlinx.coroutines/kotlinx-coroutines-core/kotlinx.coroutines/-coroutine-scope/), [Zig Uring.zig:250–267](https://codeberg.org/ziglang/zig/src/commit/24fdd5b7a4c1c8b5deb5b56756b9dbc8e08c86a8/lib/std/Io/Uring.zig#L250-L267), [Zig 0.16 release notes, I/O as an interface](https://ziglang.org/download/0.16.0/release-notes.html#I-O-as-an-Interface) |
| Actors and shared-nothing execution | Erlang specifies sender-to-receiver signal order and selective receive, Pony uses async behaviors and reference capabilities, and Verona's behaviors acquire requested concurrency owners before executing. Seastar shards services over CPU-local reactors. Use ownership boundaries and messages for workers. Within an isolate, converting synchronous emits to messages would change reentry, and mailbox ordering alone does not describe JS checkpoints. [Erlang process reference](https://github.com/erlang/otp/blob/05737d130706c7189a8e6750d9c2252d2cc7987e/system/doc/reference_manual/ref_man_processes.md), [Pony Co-Designing a Type System and a Runtime §2.3](https://www.ponylang.io/media/papers/codesigning.pdf), [Verona behaviour.h:91–154](https://github.com/microsoft/verona-rt/blob/5cb8e8cf3699fa53c8a9b8dc34e4431c40d6230f/src/rt/cpp/behaviour.h#L91-L154), [Seastar tutorial:1650–1680](https://github.com/scylladb/seastar/blob/ab1045ba533b06895dffdcc85d59713cb9277414/doc/tutorial.md#L1650-L1680) |
| Go and Tokio | Go schedules growable-stack goroutines with local and global work, timers and netpoll. Go 1.24's stack minimum parameter is 2 KiB before system allowance and rounding. Tokio's multithreaded worker uses a LIFO slot for locality, with budget and starvation controls. The useful lessons are demand-driven wakeup and local storage. Avoid preempting JS or replacing source FIFO with locality scheduling. For JS, an ordinary native call and a frame resume require no switch of machine stacks. [Go stack.go:72–88](https://github.com/golang/go/blob/3901409b5d0fb7c85a3e6730a59943cc93b2835c/src/runtime/stack.go#L72-L88), [Go proc.go:3355–3420](https://github.com/golang/go/blob/3901409b5d0fb7c85a3e6730a59943cc93b2835c/src/runtime/proc.go#L3355-L3420), [Tokio worker.rs:622–664](https://github.com/tokio-rs/tokio/blob/8182ecf2628d5e80dac52b8ed1ea466dbb0925b9/tokio/src/runtime/scheduler/multi_thread/worker.rs#L622-L664) |
| Stream fusion | Haskell stream fusion turns list operations into a step function over private state and removes intermediate lists through specialization. Rust's generic iterator methods expose a similar inlining opportunity. Staged fusion work distinguishes single-source push from demand-driven zip, early exit and nested pull. Use pull where the consumer controls demand, push for synchronous listeners and completion delivery, and fuse either into a loop where the protocol is proven. JS requires a separate effect and closing proof before using these transformations. [Coutts et al., Stream Fusion §§2–4](https://doi.org/10.1145/1291151.1291199), [Rust Iterator trait](https://github.com/rust-lang/rust/blob/4d91de4e48198da2e33413efdcd9cd2cc0c46688/library/core/src/iter/traits/iterator.rs#L39-L100), [Stream Fusion, to Completeness §§2–4](https://arxiv.org/abs/1612.06668), [Push versus pull-based loop fusion in query engines](https://doi.org/10.1017/S0956796818000102) |

The residual cost model is an design budget to check against generated code. A fused synchronous loop or fully private ready chain needs zero scheduler allocations and zero indirect resumes. A private pending child can use aligned slots in its owning caller when the lifetime proof holds. An independently live activation needs one frame allocation initially, plus observable objects and independently owned records when required. The frame size is aligned header plus the maximum simultaneously live spill storage after coloring, with added slots for address-taken state or observation. On 64-bit targets a representative 16-byte header plus two boxed values is 32 bytes before allocator overhead, optional metadata, or a queued completion. Reuse an intrusive node in a frame only when it has a single outstanding ready entry and no stale reference can survive reuse. The per-entry budget is a small constant number of queue operations and typically an indirect call into native code. Group deadlines in a heap to keep insertion and repair proportional to the log of the number of active delay groups. None of these are measurements of tsllvm.

Tail calls or inlining remove dispatch overhead on static edges. For cold functions prefer one resume entry with a state switch. Use per-state entries or small fragments where profile and locality justify the additional text and unwind metadata. Frame slot reuse is useful when it cuts bytes touched per resume, and aggressive versioning can harm instruction cache and binary size. Test both effects. Keep lazy scheduler initialization and isolate JS host rules in bitcode units so internalization and DCE can remove unused classes, adapters, and entry points. The benchmark plan below decides when to spend code or heap space.

## 3. IR and native lowering

Use one suspension terminator in `dyn` (working name `dyn.suspend`). It names the transfer kind, typed request operands, and normal and abrupt successor blocks. Its resolved handler is a region edge or a capability with a known resume signature. Ordinary throws keep their current explicit edges. JS-specific ops such as `dyn.await` perform normalization and lookup, then lower to the common suspension form. Registration and emit ops can use the same handler/effect summaries without being suspension terminators. Each continuation's admission policy and ownership stay explicit until a pass discharges them. Generic calls still target compiled native entry points.

1. **Build the semantic CFG.** The Rust/oxc frontend emits textual `dyn` with evaluation order, source spans and existing completion edges. Include start, resume, terminal and cleanup regions. Verify operand/result signatures and successor argument types, one owning route for each token, and no implicit continuation of a suspended stack or reentrant resumption of a running generator.
2. **Resolve and simplify.** In C++ MLIR, infer targets, executable effects and queue observations, resolve lexical handlers, and use the object model's identity, shape and escape facts. Specialize synchronous transfers into branches, ordinary direct calls, or fused producer/consumer CFGs. Split object-elision, frame-elision and admission-elision decisions. Apply local rewrites early, then use semantic linker summaries when available. Keep explicit effects barriers through canonicalization and CSE. TS annotations guide versioning and layout choices, with representation and shape guards on every speculative use.
3. **Split only residual suspensions.** Compute liveness across all resume and cleanup edges including loops, captures, addresses and pending completions. C++ builds a typed frame layout and an entry, resume and destruction path. Begin with ordinary LLVM functions and memory operations. Split values live only on the synchronous path away from heap state. Keep a frame in a caller-owned slot only when both owners' lifetimes and address stability have been proven. Recursive suspending activations keep distinct state, with a trampoline for long private continuation chains when needed. Ordinary recursion uses the normal native call convention subject to observable stack overflow and logical stack requirements.
4. **Lower ownership and the C interface.** Resume takes a frame and an owned typed completion. The entry consumes the token before running user code. Finish, suspend and retire each have one ownership transfer for every live field. The synchronous sentinel/TLS ABI remains at existing boundaries. Take and clear the TLS payload before reentry, suspension, or switching entries. A rejected await carries a boxed reason (including thrown `undefined`) on the throw edge. A suspended `finally` stores the prior completion and target. Its own abrupt completion replaces them. Keep lexical handler selection in the CFG. [Existing exception edges and finalizers](../../crates/tsllvm-frontend/src/codegen/exceptions.rs#L175-L362), [TLS exception slot](../../runtime/tsllvm_rt.c#L109-L119)

| Operation | Direct path and residual behavior |
| --- | --- |
| `for-of`, generator, and iterator helpers | Under guarded intrinsic iterator acquisition and a known exclusive driver, inline producer and consumer and branch back only when the consumer asks for more. Preserve close order on break, return, and throw as prescribed, including error precedence and a finalizer that yields. Guard each lookup at its spec point (the cached `next` and later `return` lookup have different lifetimes). Preserve array length, indexed prototype lookups, and holes when observable. Escaping generators hold suspended-start/running/suspended-yield/completed state; implement public brand and result objects. `yield*` uses the general delegate protocol. |
| Async function and async generator | Known callees use direct prefix calls. Await registers a continuation against normalized state with its original admission point. Keep Promise objects and generic constructor, thenable and species effects where exposed. An async generator queues demand and its response capability; the head can start synchronously where specified and only the active request drives generator state. `for await` preserves async-from-sync wrapping, awaiting of results and closing, including errors and any competing jobs. |
| `while`, classic `for`, `for-in`, and throw | Lower to ordinary CFG. Preserve per-iteration captures for lexical loops. Resolve known throws to existing branches, then lower through the regular sentinel/TLS ABI across opaque synchronous calls. An enumerator may use shape-specialized keys or its generic enumeration state. It only needs a suspendable frame when its surrounding function suspends. |
| Emit and external sources | A known emitter and listener snapshot become native calls with the correct receiver, return, and throw edges. Revalidate assumptions for nested emits and model listener-list mutation (copy on write when necessary). OS and timer registrations publish native entries via the same dispatcher when eligible. Clearing or aborting invalidates the relevant generation and retains storage until acknowledgement or safe removal. |

Use the [intrinsic registry and watchpoint model](../principles.md#2-built-ins-are-real-replaceable-values-optimized-under-guards) for Promise methods and constructors, emitter methods, iterators and timers. Track the actual receiver, prototype/shape, native callable identity, and any constructor/species or hook assumptions. The intrinsic Promise used by await is distinct from an ordinary read of the replaceable global `Promise`. Generic code must still implement lookup and calls at each language-defined point. Invalidate on shape or prototype changes, observable writes, and escape to code with unknown write effects. A saved native function remains callable after replacement. Recheck after reentry or resumption when assumptions can change. A failed guard enters compiled generic code from the current state with its completion and live ownership, without replaying effects. Initially use pre-effect guard sites or choose the generic path ahead of time. Add mid-activation materialization only with a tested state mapping, including handled bits, identity and outstanding registrations.

Mutable and TDZ-sensitive captures keep stable cells. Existing immutable capture copies can become slots. Escaping closures retain environments independently of frames. Annotate roots and retain edges for frames, active jobs, listener snapshots, pending reactions, timer handles and request payloads. Settlement moves ownership from the reaction cell to ready work. RC insertion precedes reuse based on uniqueness. Use the planned tracing/trial-deletion backstop for cycles such as frame → Promise → reaction → frame, and reserve hooks for weak entries and weak-reference keep-alive boundaries. A live object can own storage without keeping the process alive. [Closure ABI](../product.md#first-class-functions-and-closures-now), [verified memory research](../../research/verified/12-memory-runtime-and-papers.md)

For switch statements with at least four distinct int32 literal labels, a
Number predicate and an exact signed int32 round trip select native
`cf.switch` dispatch. A mismatch can jump to the default because a
non-Number or a Number outside this exact domain cannot match any eligible
label. The first duplicate owns the table entry. All bodies retain source
order and the same break and fallthrough edges. Switches with evaluated
case expressions use the general source-ordered search.

### Logical stack sites

Use a logical PC to identify a frame's current source site across inlining
and suspension. The LLVM lowering can represent the PC as an address into
read-only, independently discardable records derived from MLIR locations.
Keep the source line and column separate from the frame's display name and
use Node's UTF-16 column when it differs from the compiler's byte column.
Record the UTF-16 offset into the script and the enclosing function's
coordinates for CallSite introspection.
The host supplies display names and paths for frames whose formatting depends
on the calling form or the loader. Capture these PCs at Error construction
and defer formatting to stack access. Async ancestry, host frames and stack
hooks need their own capture semantics before the frontend can enable those
stack accesses.

A native call scope publishes its logical PC in a thread-local chain.
The source frontend requests scopes for ordinary calls, spread calls and
construction when a module in the graph can observe a stack or uses an
unresolved computed member. It publishes the caller's site after argument
evaluation, using the property token for member calls and the `new` token
for construction.
Property reads publish a source scope while an accessor runs.
A strict call in tail position (ECMA-262 IsInTailPosition) publishes no
scope: under proper tail calls its caller's frame no longer exists, so the
stack omits that frame where Node, which has no proper tail calls, shows it.
A direct call to a strict function that only returns a literal, `this`, a
function or an initialized binding needs no scope, because the callee can
neither throw nor capture a stack.
A scope's frame occupies native stack only while its call runs, so it is not
reserved across a later tail call of the same activation.
The executable linker can omit automatic capture and the capture method
when the program has no logical sites, explicit capture, or lookup that
could expose the method.
Lowering reserves space in the calling activation, including for a call in
a loop. The caller restores the prior scope before dispatching a normal
or exceptional completion. A scope ends before suspension. Async ancestry
comes from the Promise reaction records described in the async design.
Ahead-of-time eval publishes its caller's site before entering the generated
script. Indirect eval also publishes the original eval function for identity
trimming and displays its built-in frame. Script PCs retain the eval origin
or source URL and use coordinates from the original source string, including
when parsing inserted a strict-mode directive.
An observed async function's await reaction stores its source PC. During
resumption, capture follows the result Promise through pending, single
await reactions. Native `Promise.all`, `Promise.allSettled`, and
`Promise.any` element reactions contribute an index frame and continue
through their result capability. Capture stops at a settled Promise or
any other reaction shape.
Capture copies the bounded sequence of read-only PCs into managed storage
owned by a private slot on the target. The property layout follows the
[Error stack accessor proposal](https://tc39.es/proposal-error-stack-accessor/),
not V8: `Error.prototype.stack` is a configurable, non-enumerable accessor
and Error instances have no own `stack`. The getter returns `undefined` for
an object without [[ErrorData]], and otherwise formats the instance's
snapshot on first access and caches the result. The string keeps Node's
format. The setter requires a string and creates or sets an own `stack` on
the receiver, refusing `Error.prototype` itself. `Error.captureStackTrace`
still defines an own `stack` accessor on its target, as Node does; its
assignment stores the replacement without formatting the snapshot.
Error construction reads the frame limit after message and cause
evaluation. The constructor captures when a source call scope is active.
An active scope can root its function object when capture needs to trim
through a caller. A direct call carries this identity when its declaration
already materializes a function object. Trimming skips through the nearest matching function
identity and applies the frame limit to the remaining sites. An absent
match yields an empty trace, including when another closure has the same
compiled entry.
The PC records construction and async flags outside the display name.
When construction is observable, the function's native new-target
argument selects the source PC's construction flag.
At synchronous process entry, the bottom source PC selects the pinned
CommonJS or ESM loader frames, including their names and source coordinates.
A module resuming from await uses its
reaction ancestry. The default stack and `CallSite.prototype.toString`
can share the frame formatter,
with the line prefix supplied only for the default stack.
The first read of a snapshot can call `Error.prepareStackTrace` with the
captured object and an array of CallSite objects. The default formatter
can consume PCs directly until a hook makes the realm's CallSite prototype
observable. Subsequent formatting honors changes to CallSite coercion.
Function and receiver identities are available to CallSite reflection
until the first strict frame. That frame and older frames hide both.
Publishing a sloppy receiver can expose the realm global through
`getThis()`. Realm reachability accounts for that escape when deciding
which native services to keep.
Method and receiver type names can still be captured from ordinary data
properties and accessor descriptors in strict frames.
Synchronous generator resumes publish a source-less frame for the
active `next`, `throw` or `return` method.
Timer, immediate and tick callbacks publish the corresponding Node host
frames. Timer and immediate callbacks also carry their host method names.
A nested stack read during the callback uses the internal formatter.
If the hook recaptures the holder, a successful return caches its result in
the holder's current snapshot. `Error.captureStackTrace` is a replaceable
native function that delegates to the same snapshot operation as Dyn IR.

### Native stack limit

Deep recursion throws Node's catchable `RangeError: Maximum call stack size
exceeded` instead of faulting. Compiled code compares the stack pointer with
a per-thread limit on entry.

- `tsllvm-insert-stack-guards` puts `dyn.stack.guard` at the entry of each
  function with a boxed result that can be reentered: a member of a direct
  call cycle, or an entry whose symbol escapes to closures, the runtime or
  another module. Every unbounded recursion passes through such an entry. A
  private function whose callers are all known and which lies in no cycle
  stays unguarded, so its result can still be narrowed. A resume entry is
  left to the runtime entry that resumes it.
- The guard stays an opaque runtime call through LLVM optimization, so
  inlining does not copy it into callers. Afterwards a function can keep only
  the first guard of its entry block, and only one function per call-graph
  cycle keeps it. The graph covers the whole program with the runtime: an
  indirect call reaches the functions of its type whose address is taken,
  and a call to a declaration reaches the functions passed to declarations.
  The pass removes one guarded function from each cyclic component and
  repeats until no cycle has one. Mutual recursion then checks in one of its
  functions, and leaf closures and acyclic chains check nowhere. A cycle
  with no guarded function is runtime recursion, which bounds its own depth.
  A library or a separately linked runtime keeps every entry guard of a
  function that calls out.
- The kept guard becomes a compare with the thread-local limit and a branch
  to a cold thunk that raises the RangeError and returns the exception token.
  Failing there must look like failing at entry, so the compare moves forward
  only across instructions without side effects and into blocks entered from
  that path alone, and stops before the first call or store. A path that
  returns first, such as the base case of a recursion, does not check.
  In a Linux x86-64 executable this is `cmp %fs:limit@TPOFF, %rsp; jb thunk`,
  and a frameless function stays frameless.
- A thread measures its stack before it runs compiled code: `main` and each C
  export entry call `pthread_getattr_np` on Linux or
  `pthread_get_stackaddr_np` on Darwin. A thread that has not measured has a
  zero limit and is unchecked. The limit leaves a 256 KiB reserve, or a
  quarter of a stack under 1 MiB, for `catch` and `finally` handlers and the
  runtime calls they make. While the RangeError is built the limit drops to a
  quarter of the reserve, so error construction and stack hooks can run.
- `-Xllvm -tsllvm-stack-guards=0` removes the checks.

A guard region with a `sigaltstack` SIGSEGV handler would add nothing to the
path that does not overflow only if every fault landed at the start of a
checked function, before it changed any state, so that the handler could
resume at a stub returning the exception token. Compiled code gives no such
point:

- On x86-64 the caller's `call` writes the return address below its own
  frame. When the caller's frame ends at the guard, the fault lands on that
  `call`, in the middle of the caller. Returning the token there is correct
  only if the callee follows the sentinel ABI, which a runtime C callee does
  not.
- A prologue that has pushed callee-saved registers, or an AArch64 prologue
  that starts with `sub sp` (frames over 512 bytes), has changed registers
  and the stack pointer before its first faulting store. Resuming at the
  caller needs the unwind tables to restore them. The runtime does not link
  an unwinder.
- Shrink wrapping moves the prologue past the function's first blocks, which
  can store to the heap. A fault there would throw after a side effect, so
  checked functions would need shrink wrapping disabled.
- Runtime C and unchecked functions cross the guard too. Such a fault has no
  completion to deliver, so it could only end the process.

An explicit probe as the first instruction would avoid most of this, but it
is an added instruction, like the compare it replaces. The compare stays.
## 4. Residual dispatcher and OS adapters

FFI callback registration is synchronous and owned by its library handle.
The native closure binds one compiled JS callable to an address. The callback
enters the ordinary call ABI on its registering thread without enqueuing a
job. Unregistering the callback or closing the handle retires the address.
Foreign callers hold a borrowed address and must end its use before retirement.

### One dispatcher, policy-defined eligibility

Use a single owner-thread dispatcher. The queues may share backing storage when that improves locality. A ready record contains a native entry and owned payload (or frame), an admission class, and any batch or resource generation needed for validation. Attach context and hook data only when reachable. Implement constant-time append and selection from the eligible class using head/tail indexes per class. Within a class, insertion defines order. Batch markers or admission generations constrain how much is visible. Prefer embedded records or a chunked slab for locality. Start with an empty or singleton fast path and spill only as occupancy grows. Use neither a global ordered heap of ready work nor a scan over ineligible entries. Pending frames wait on their producer and do not get polled. A callback becomes runnable because a producer publishes it, because its consumer requests it, or because its deadline becomes eligible.

Implement Node ordering as eligibility transitions at the few boundaries where JS can observe it. A fixed priority of tick over Promise over timer is insufficient. It would let a tick interrupt an ongoing job drain and let an immediate posted by an immediate enter its own batch. Use an explicit checkpoint mode and a batch fence. The core dispatcher knows how to admit, invoke and retire typed native records. The Node policy chooses classes and entry and exit boundaries.

- **Checkpoint entry.** A normal outer callback first drains jobs when no tick is scheduled, even with a rejection pending. It enters full processing when a tick or rejection is then pending. The between-callback checkpoint has that fast path only when neither tick nor rejection work is pending. A skipped or nested scope does not enter a checkpoint. ESM bootstrap enters inside the job drain. Carry async context and scope flags on actual callback boundaries, then restore them on exit.
- **Checkpoint progression.** If entering full processing, admit ticks in append order until exhausted. Then admit jobs in append order until exhausted, including assimilation, reaction and explicit microtask jobs that register more jobs. Restart at ticks if any are pending. Otherwise deliver rejections when flagged. Drain late-handled notifications, then detach the insertion-ordered candidates for this delivery. Keep the live pending map separate so listeners can register new reports, and preserve the detached batch even if a listener handles another candidate in it. Repeat tick/job eligibility if rejection processing ran code, warned, or left pending work as the oracle specifies. Suppressed candidates can still affect the rejection ID sequence. Store reported identities weakly and retain them strongly through any queued notification. Keep fault edges for scope failure, handled job throws, tick recovery, and fatal process termination. Never cap a JS checkpoint for fairness. [Node callback scope:138–212](https://github.com/nodejs/node/blob/e9c277643b0249c50f6e6de5413be8a88ea11b6a/src/api/callback.cc#L138-L212), [tick and rejection rules:63–109](https://github.com/nodejs/node/blob/e9c277643b0249c50f6e6de5413be8a88ea11b6a/lib/internal/process/task_queues.js#L63-L109), [rejection delivery](https://github.com/nodejs/node/blob/e9c277643b0249c50f6e6de5413be8a88ea11b6a/lib/internal/process/promises.js#L369-L416)
- **Host admission.** Give each native wait or nonblocking harvest an admission generation. On the initial live entry, including reentry after `beforeExit` adds live work, allow the oracle's initial due-timer admission before harvest. Otherwise an already runnable immediate forces a nonblocking harvest, so ready provider callbacks for that admission window can precede the immediate fence. Normalize completions into delivery entries. Carry deferred deliveries into the next eligible window and allow bounded completion follow-up where the source provider exposes it (for example, Unix pending write callbacks, whose oracle budget is eight batches after poll). Fence the immediate batch after the provider delivery window. Deliver the fenced immediates, then eligible close notifications, then due timers using a fresh clock sample. Work published by an immediate for the immediate class goes beyond its fence. Each transition can be driven by one ready record or by the last record of a batch. Omit empty transitions whose sampling and eligibility effects are absent. This retains the ordering barriers visible to callbacks and allows source-specific admission without prepare/idle handles or a general libuv phase API. A provider that cannot reproduce its observable admission contract stays gated. [Unix oracle:427–483](https://github.com/nodejs/node/blob/e9c277643b0249c50f6e6de5413be8a88ea11b6a/deps/uv/src/unix/core.c#L427-L483), [Node immediate fence and recovery:519–600](https://github.com/nodejs/node/blob/e9c277643b0249c50f6e6de5413be8a88ea11b6a/lib/internal/timers.js#L519-L600), [Node native timer and immediate wrappers:1748–1846](https://github.com/nodejs/node/blob/e9c277643b0249c50f6e6de5413be8a88ea11b6a/src/env.cc#L1748-L1846)

Use one monotonic deadline heap inside the dispatcher, keyed by delay-group expiry and the oracle's group tie-break ID. Entries within a group retain their insertion order and start timestamps. Match delay conversion and warnings, sample one time per due batch, update group expiry and ID on deferral, and sample the interval callback's start for repeat scheduling. Admit one next callback at a time, carrying the timer list/batch cursor across the between-callback checkpoint. Match when the oracle picks the next candidate relative to that checkpoint. Retain a reference if cancellation can remove the selected timer, then test its live callback state before invocation. Do not precompute a flat FIFO of all callbacks that were initially due. Preserve handle refresh, clear, disposal, primitive conversion, and receiver semantics. An unobserved handle can share the registration's native storage. A timing wheel can replace the deadline index if it preserves group ordering and sampling and wins at measured cardinalities. Sleep to the earliest eligible deadline when there is no ready work and a liveness token remains. [Node lib/internal/timers.js:215–368, 426–447, 507–722](https://github.com/nodejs/node/blob/e9c277643b0249c50f6e6de5413be8a88ea11b6a/lib/internal/timers.js#L215-L722)

The single-isolate Atomics implementation keys waiters by the identity of
the shared backing store and byte offset. A synchronous wait uses a private
Linux futex word and a monotonic deadline. A `waitAsync` call stages its
unreferenced deadline in the dispatcher, and `notify` cancels that deadline
and publishes the Promise settlements as a foreground batch. The batch
settles every selected waiter in FIFO order before running the Promise
checkpoint. A pending asynchronous wait cannot keep Node alive.
[Pinned Node foreground adapter](https://github.com/nodejs/node/blob/v26.13.1/src/node_platform.cc#L495-L587)

The Node profile compares the Number passed to `Atomics.isLockFree`
directly, so a fractional width returns false. ECMA-262 uses
`ToIntegerOrInfinity` here. The pinned Node data operations snapshot view
length before index coercion and revalidate after value coercion. Its waits
and `notify` validate against the current length after index coercion.
[Pinned Node Atomics built-ins](https://github.com/nodejs/node/blob/v26.13.1/deps/v8/src/builtins/builtins-sharedarraybuffer.cc) · [ECMA-262 Atomics](https://tc39.es/ecma262/multipage/structured-data.html#sec-atomics-object)

Native functions can create Promise work through an ordinary exported or
aliased value. A native call that does so may activate the existing dispatcher
on first use. The executable entry drains that dispatcher after synchronous
module evaluation if compiled code has not already drained it. The built-in
manifest records which modules and realm bindings can activate the dispatcher
lazily, so the linker can retain that entry for the programs that reach them.
For a realm binding with a lazy entry, literal property accesses on the realm
or a possible realm receiver retain the named binding. Unknown keys and
escaping receivers retain the full realm. The linker includes compiled
accessor bodies because an inherited accessor can receive the global object.
Formatting and
other synchronous utility entries do not activate the loop.

### Completion providers

Expose a small C boundary for submission, deadline-or-wakeup wait, ingress drain and cancellation acknowledgement. The portable record carries operation identity and generation, result or error, and an owned resource or buffer association. No adapter invokes JS on a kernel or pool thread. The isolate stamps admission order during harvest. Global arrival order across unrelated requests is an input. Same-resource dependency and ordering required by the JS API belong in that adapter and survive batched syscalls. Never use wall-clock sorting to infer causality. Backpressure can pause submissions or stream demand. It cannot discard a Promise job or alter which JS callback ran.

- **Linux.** Prefer direct `io_uring` where available, with batched submissions and CQ harvests. Pollable descriptors can use `epoll` and nonblocking operations where ring operations are unavailable or a sandbox disables the ring. Use a bounded, lazy worker pool for non-pollable operations such as unsupported file/DNS calls, with an eventfd wakeup to publish completions. Check ring capabilities, drain under pressure, and account for buffer lifetimes and partial results. The cancel request's completion does not retire the original request's owned state. The original terminal completion can race cancellation or include more results on multishot operations. [liburing io_uring_enter(2)](https://github.com/axboe/liburing/blob/80272cbeb42bcd0b39a75685a50b0009b77cd380/man/io_uring_enter.2), [io_uring_prep_cancel(3):91–120](https://github.com/axboe/liburing/blob/80272cbeb42bcd0b39a75685a50b0009b77cd380/man/io_uring_prep_cancel.3#L91-L120)
  The filesystem provider submits blocking operations to the bounded worker
  pool. Linux waits on its eventfd through epoll, and Darwin uses a kqueue
  user event. The isolate takes a single completion batch before its
  immediate fence and checkpoints each delivery. The dispatcher owns the
  pending requests, their managed roots and their liveness until admission.
  Requests own their native path bytes, and no worker inspects the JS heap.
  The operation table for access, unlink and rename supplies path validation
  metadata, the native call and the errno translation for both synchronous
  and Promise entry points. The isolate chooses the delivery policy. The
  synchronous adapter executes once, and the worker adapter retries EINTR
  before its existing completion admission.
  Whole-file writes prepare the same byte span on the isolate. A synchronous
  write can borrow a view's span for the call. A request submitted to the pool
  owns its span, including a copy when the source is a view.
  A supplied read-buffer callback runs after the open and metadata work
  returns to the isolate. The isolate checks abort again after the
  callback and submits only the close when the signal has aborted.
  Linux Promise-based unlink probes a native io_uring instance on first use.
  The ring stays bounded by its request slots and delivers terminal results
  in the shared eventfd harvest. The blocking pool handles an unsupported
  ring or operation and submissions that could not enter the ring.
  `TSLLVM_IO_URING=off` forces the pool for comparison. The owner can request
  ring cancellation by the original token. The cancel CQE releases its
  submission slot, and the original CQE acknowledges terminal ownership.
- **DNS.** `node:dns/promises.lookupService` submits `getnameinfo` to a
  lazy lane with up to two threads and its own waiting queue. Blocking name
  lookups cannot occupy the filesystem workers. Both lanes publish to the
  same finished queue and wakeup, and the isolate creates the result and
  settles the Promise at the request's admission checkpoint.
- **FIFO reads.** A path-based `fs.promises.readFile` can switch a FIFO it
  opened to nonblocking reads after the worker returns the descriptor.
  The epoll or kqueue wait harvests descriptor events alongside worker
  completions. Each one-shot registration has a fresh generation. The
  dispatcher removes the registration before delivery, reads only at the
  admission point, and rearms if there is more data to read. The worker
  still handles open and close. Explicit nonblocking opens and reads with
  a caller-provided buffer or signal continue to use the existing FS path.
- **BSD/macOS.** Use `kqueue` readiness and synthesize completion after the actual nonblocking operation makes progress. Handle EOF, would-block, partial transfers and rearming according to the filter and flags. Use pool completion for unsupported blocking operations. A coalesced readiness notification may produce more than one completion. [FreeBSD kqueue(2)](https://man.freebsd.org/cgi/man.cgi?query=kqueue&sektion=2)
- **Windows.** Use IOCP and overlapped I/O, with completion consumption on the isolate owner. Account for synchronous success and any handle mode that skips completion packets. Cancellation and close may still deliver a terminal completion, so keep the overlapped state and its buffer alive through retirement. Exercise the Windows oracle's batch and close eligibility separately. [Microsoft I/O completion ports](https://learn.microsoft.com/en-us/windows/win32/fileio/i-o-completion-ports), [Windows oracle:701–757](https://github.com/nodejs/node/blob/e9c277643b0249c50f6e6de5413be8a88ea11b6a/deps/uv/src/win/core.c#L701-L757)

Give each registration a terminal transition and a generation stable across enqueue, consumption and cancellation. A cancelled or aliased generation cannot invoke stale JS, including when a descriptor number is reused. Release the adapter's references only once the kernel or pool cannot reach the buffers. Keep that storage accounting separate from JS-visible liveness and from API-specific abort effects. Do not infer default-compatible ordering from raw CQ ring order. Port each API together with a source-traced callback/close and liveness contract and differential tests against controlled Node stimuli. Linux is the first delivery target.

Cancellation redirects a pending request's terminal delivery to the owner's
cancellation callback. Removing a readiness watch or a waiting worker job
publishes a terminal acknowledgement. A running worker finishes before it
publishes, and a completion already harvested by the owner is delivered once
with the selected callback. The pending roots and native request remain live
through that admission.

### Stdio writes

Port Node's observed Writable admission and drain ordering to native code.
Files and Unix terminals write synchronously. Unix pipes and sockets try a
nonblocking write and keep the unsent bytes in a FIFO. The same generation-safe
readiness provider used for FIFO reads admits one-shot write readiness. Count
each chunk's full length through retirement. Try the buffered group before
running the active group's callbacks, and defer synchronous buffered callbacks
to a tick. A group that leaves the queue empty emits any pending `drain` before
its callbacks.
Console records on an open stdio stream follow queued writes. Pending writes
keep the loop alive through natural exit. Explicit exit can leave bytes queued.
[Node process I/O](https://nodejs.org/download/release/v26.13.1/docs/api/process.html#note-on-process-io) · [Node Writable ordering](https://github.com/nodejs/node/blob/v26.13.1/lib/internal/streams/writable.js)

### Fatal source locations

Fatal source excerpts and JavaScript stack frames have separate lifetimes.
For a primitive or non-Error object thrown from CommonJS, the fatal excerpt describes the current
throw statement. A catch discards its provenance. A finally that resumes a
throw preserves it in an ordinary native completion slot across any nested
work. The slot holds the address of a discardable, read-only excerpt record
and allocates no frame snapshot. ESM startup exceptions in these categories acquire
their fatal location at Node's loader rethrow boundary, including when
evaluation suspends. Timer and tick callbacks retain the source location
of the throw. A non-Error value escaping a queued microtask follows Node's
anonymous callback location.
Generated code uses `dyn.raise_at`, `dyn.exception_site` and
`dyn.resume_raise`. C runtime callers take and restore the pending value
and its borrowed source site together to preserve provenance through
host dispatch, nested formatting and synchronous iterator closing.
Fatal inspection of non-Error objects runs after the completion reaches the
host. It uses the shared inspector at depth five with custom inspection
disabled and roots the thrown value across observable `stack` property
reads. For an Error with an own stack, startup reports use the CommonJS
throw excerpt or the ESM creation excerpt from its first captured PC.
Eval excerpts use the evaluated script's source URL or Node's anonymous
script label, with coordinates from the evaluated text.
When ESM has no usable creation frame, the report uses the loader rethrow
excerpt. Queued microtask Errors and unhandled Error rejections also use a
captured creation excerpt when one is available. The shared inspector
formats Error stacks and own properties in fatal reports, including errors
nested in ordinary objects and Errors whose stack property was deleted.
If a fatal stack read throws, the host can fall back to a previous stack
value or to the original exception's name and message.
[#247](https://github.com/Rajaniraiyn/tsllvm/pull/247),
[#266](https://github.com/Rajaniraiyn/tsllvm/pull/266),
[#278](https://github.com/Rajaniraiyn/tsllvm/pull/278),
[#513](https://github.com/Rajaniraiyn/tsllvm/issues/513)

### Liveness and workers

Count liveness tokens for referenced handles, active requests and pending close work that the Node API keeps alive. Model each source separately. A pending Promise, suspended frame, listener alone or unref'ed timer is insufficient to keep the process alive. Unref'ed work can still run while another source keeps the process live. Drain mandatory startup/checkpoint work, then decide natural exhaustion before blocking or admitting more host work. Release a liveness token at its logical host boundary, independently of when kernel storage can be retired. When exhaustion triggers `beforeExit`, run its callback and checkpoint and reread liveness. New referenced work reopens admission. Final natural exit checks stalled top-level await (status 13 where applicable) and has the oracle's final callback boundary: next ticks registered during exit are skipped, while an exit-listener microtask can affect status. Explicit exit has no additional drain, and fatal exit follows its own handler path. With asynchronous native embedding, the embedder owns external polling and must honor scope and thread ownership before entering compiled JS. [Node main loop and idle exit:23–79](https://github.com/nodejs/node/blob/e9c277643b0249c50f6e6de5413be8a88ea11b6a/src/api/embed_helpers.cc#L23-L79), [async design §2](async-lowering.md#2-node-host-scheduler)

For parallelism, give a worker its own isolate, heap, dispatcher and observation state. Deliver mail via an ingress queue, honoring each transport's message order, clone and transfer semantics, delivery checkpoints, ref/unref, and termination. Move ownership of transferable buffers explicitly. Keep shared memory and Atomics in their own memory model and require effect summaries to account for external observation. Use per-worker scheduling and non-atomic RC on isolate-local objects. Work stealing can service native I/O or independent isolates when permitted; it must not change event order or execute a JS activation from one isolate concurrently on another worker.

For a linked graph that can suspend during evaluation, each source module has a
native evaluation record alongside its instantiated binding slots. A depth-first
walk assigns cycle roots and counts outstanding async dependencies. The shared
suspension transform compiles each top-level await body and the Promise dispatcher
delivers its completion. One completion gathers all newly eligible synchronous
ancestors and runs them by async evaluation order in that same reaction. An
async ancestor starts its own suspendable frame. Dynamic imports wait on the
cycle root before reading the namespace. Rejection propagates the same value
through the pending parents. Entry evaluation is tracked separately from
unhandled user Promises and from host liveness. [ECMA-262 cyclic module evaluation](https://tc39.es/ecma262/multipage/ecmascript-language-scripts-and-modules.html#sec-innermoduleevaluation)

## 5. Implementation and verification

| Phase | Scope and release gate |
| --- | --- |
| 1. Pull protocol and sync frames | Keep existing exception CFG. Implement generic iterator protocol and closing first so `for-of`, `yield*` and combinators can reuse it. Add the C++ suspension verifier and frame split with synchronous generator begin/resume/close. Stage `for-in` with object enumeration work. Bring up the known private generator loop from the same IR and exercise early consumer exit, `return` entering a yielding finally, reentrancy and throwing accessors. No host dispatcher is needed for this phase. |
| 2. Promise and JS checkpoints | Use materialized Promise state with full lookup and reaction order, and await via the shared split. Implement native queue eligibility and rejection modes, common and module entry boundaries as the module graph becomes available, and logical stacks and hooks before claiming those observable surfaces. Add async generators and `for await` using the iterator and Promise pieces, including request FIFO. Preserve the dependency gates and detailed Promise test cases from the async design. |
| 3. Native host | Add EventEmitter with synchronous list, error and capture semantics. Add monotonic timer groups, immediate eligibility, cancellation, referenced lifetimes, natural/explicit/fatal exit, then the Linux completion adapter one host API at a time. Port BSD/macOS and Windows with their own readiness and ordering coverage. Close, write and synchronous-provider paths need fixtures before enabling an API. |
| 4. Broader elimination and workers | Prove private Promise/result/frame elision first, then implement empty-frontier admission elision, guarded listener and iterator fusion, and finite pure chain collapse. Wire semantic linker summaries as available. Add worker ingress and shared-memory semantics after single-isolate order and resource teardown are validated. |

Each implemented construct or optimization needs e2e fixtures in `tests/e2e/*.js` and FileCheck cases in `tests/filecheck`. Use the following gates for each phase.

- Use `mise run test` for IR invariants. Check direct and generic entries, completion edges through finally and close, live frame slots, GC roots, guard placement after reentry, and separated job boundaries. Require their absence in the closed-world cases where proven. Inspect linked IR or object symbols for unused scheduler, timer, adapter and instrumentation removal. Test the verifier's rejected token states and compile errors naming unsupported constructs.
- Use `mise run difftest` and `mise run difftest:all` to compare Node output across `-O0` and `-O2`, hint modes and boxed encodings. Compare bytes for deterministic outputs. Reuse the subprocess harness for diagnostic bytes and exit checks, and extend it for mode-specific environments. Control filesystem paths, locale and TTY settings. Assert volatile fields separately. Cover ticks added during jobs and vice versa, distinguish return from thenable adoption, and test catch attachment before and after reporting, all five rejection modes, fault recovery, and natural/explicit/TLA exit. Include cancellation within a due batch, immediate nesting, refresh and interval timing with a virtual clock, socket/pipe callbacks with handshakes, and stream close order. Include synchronous listener mutation/reentry and a wrapped saved built-in; mutate an assumption in a getter or suspended sibling to exercise guard misses.
- Use `mise run test262:exec` for iterators, completions, generators, Promise and async cases with the `$DONE` handshake. Update expected-pass coverage only when the required semantics land. Ratchet real workloads through `mise run corpus` with packages that patch built-ins, use event dispatch, and rely on process liveness.
- Build a small reference transition system independent of the ready store. Feed the C dispatcher a scripted clock and deterministic completion provider and compare observable traces over bounded state spaces. Check admission constraints, no duplicate resumption, preserved cancellation generations, ownership at quiescence and absence of lost wakeups. Inject deliberate wrong priority and batch-fence mutations to test the oracle. Check traces from production adapters separately.
- Generate bounded JS programs in TypeScript on Node 26, varying nesting, module entry, known producer/consumer shape, throws, captured state, settlement and handler attachment, promises, generators, timers, immediates and cancellations. Stamp outputs with registration and callback IDs. Compare exact output and status when deterministic. For race cases derive constraints from the API/source and controlled stimuli, then require both traces to satisfy those constraints. Repeated Node runs help find races but cannot define a whitelist of all valid traces. Save seed, module mode, exact oracle/OS versions, stimuli and trace, shrink the program while preserving the ordering failure, and promote it to a fixture. Split bounded CI replay from longer fuzz and stress runs. Include long private chains, starvation probes with subprocess timeouts, bursts of completions, and close or cancel races.

Extend `mise run bench` with same-program native variants for generic splitting, switched resume, and proof-driven direct code. Measure allocations by kind, live frame bytes and bytes touched per transition, resumes and ready operations, peak RSS, cache misses, branch misses, text and unwind data size, startup, compile time, throughput and tail latency. Include generator pipelines, a private chain with and without a sibling observer, fanout, reentrant emitter dispatch, timer cardinality, and I/O load with measured syscall and context-switch counts. Report hardware, target, sample spread, and linked size under size and speed profiles. Consume identical outputs and hold observer conditions fixed. Use those measurements to choose frame entry style, pooling, deadline index, and specialization budget. The expected scheduler cost for a purely synchronous executable is zero linked scheduler code, zero initialization and zero allocations attributable to scheduling.

The Linux `bench:io` task runs the same executable with default selection
and with the ring forced off. It times submission through the Promise
reaction and reports p95 and p99. Separate runs with `TSLLVM_IO_STATS=1`
count harvested wakeups, nonempty batches and successful ring operations.
The ring count identifies runners that use the fallback for every request.

## 6. Risks and profiles

- **Strong ordering can starve the host.** An endless job or tick drain can indefinitely delay I/O and timers. Entry classes, batch fences and rejection checks consume cycles when observable. The default must reproduce starvation, cancellation points and error routing. Eliminate that work through proof and LTO.
- **Provider timing and identity cost real work.** Different readiness APIs, poll batching, clock granularity and thread pools make platform exactness a per-API obligation. Async hooks, AsyncLocalStorage, weak reference keep-alive, Error stacks, Promise identity, warning IDs, resource handles and FFI callbacks can force extra state or constrain safe point placement. Keep materialized paths and exact diagnostics for supported features. If a construct or target lacks its required semantics, report it at compile time where the unsupported operation is identifiable. Gate dependent surfaces when a dynamic use would otherwise reach an incomplete native path.
- **Compact storage requires explicit lifetime proof.** Interior frame pointers, cancellation acknowledgements, imported effect summaries and recursive captures can extend lifetimes unexpectedly. Use independently owned frames until address stability and all retain/drop paths are verified. Stackful switching and full CPS remain prototype baselines for other frontends and deep call chains; JS frames do not require multi-shot continuation copying.
- **Profiles must advertise semantic changes.** Default to Node-exact behavior for supported APIs. Offer a semantics-preserving optimization off-switch for verification. A separate opt-in relaxed runtime profile could offer fair host admission under an endless checkpoint or alternate ordering for otherwise eligible host callbacks. Require each deviation to be explicit, documented with its ordering and liveness contract, and tested separately. Direct and fused code under the default profile must pass the same oracle. Keep relaxed behavior out of the first implementation.
