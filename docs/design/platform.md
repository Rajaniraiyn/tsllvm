# Platform contract and target capabilities

Compile for an explicit deployment profile. Give each OS a native implementation
and retain only the facilities reachable from the compiled program. Node on the
target OS is the oracle for its observable behavior. ECMA-262 governs the
language on every target. The goal is JS/TS as a systems programming alternative
to Rust, C, C++ and Zig, with the startup, footprint and throughput to compete
with JS runtimes and other AOT compilers. Synchronous code can compile down to
ordinary calls, branches and direct OS calls. There is no interpreter, libuv,
or pair of always-on microtask and macrotask queues. Observable jobs that survive
optimization use the shared native dispatcher.
[Principles](../principles.md) · [Execution substrate](execution-substrate.md)

## Target and link demand

| Compile-time input | Decision |
| --- | --- |
| LLVM triple and ABI | Set object format, calling convention, data layout and pointer constraints. Validate both boxed encodings against the address ranges the target allocator can return. LLVM code emission alone does not qualify a target. |
| OS and deployment floor | Record the minimum OS release and, on Linux, kernel floor separately from libc. A distro profile can supply defaults and restrictions, including a container policy, but distro name and build-host kernel are insufficient evidence. An unspecified floor keeps the documented baseline and permits probing for accelerators. |
| libc and sysroot | Select glibc, musl, bionic with NDK API floor, Darwin libSystem, Windows CRT and ABI, or none. Record header, CRT and symbol availability separately from kernel facilities. |
| CPU baseline | Resolve CPU, instruction sets and atomic widths at compile time. Use baseline instructions by default. Optional multiversioning selects a native variant once on demand, including OS support for extended register state where required. Explicitly guaranteed features compile straight to that variant. |
| Host facilities | Declare threads, virtual memory, filesystem, networking and process services, plus finer capabilities such as monotonic or wall time, secure entropy, async completions, dynamic loading and executable pages. A host callback can satisfy a particular requirement when its ABI and behavior are part of the target profile. |

The generated x86-64 program defaults to x86-64-v2. SSE4.1 rounds scalar
binary64 values without a libm call. Select `-C target-cpu=x86-64` for
SSE2-only deployments. Separately built runtime and provider objects keep
the CPU floor of their build toolchain.

Record capabilities as **guaranteed**, **optional with an equivalent native
provider**, or **absent**. A guaranteed capability needs the ABI, API floor
and deployment policy to support the selected operation. An absent one drops
its provider. A reachable operation with no valid provider produces a compile
error at the construct, for example `node:child_process.spawn requires process
creation on this target`. Select per operation. Pure `path.win32` works on a
target without a filesystem. A reachable saved built-in or dynamic member read
can demand a provider even when the program has no direct call. Use the same
conservative reachability as intrinsic materialization.

Extend the [intrinsic manifest](unified-core.md#intrinsics-and-built-in-modules)
with requirements on the native entries, then resolve them in the existing
reachability and link-demand path. Keep capability dependencies in cached
summaries and compute their transitive closure across generic and specialized
entries, including exported C functions and native callbacks. Link only selected
bitcode and support libraries, then internalize and run LTO and section pruning.
A direct call and its saved callable share the same semantic implementation.
Compile-time platform facts neither freeze JS properties nor replace the
[watchpoints and scoped proofs](value-facts.md) for those properties.
[Semantic link view](unified-core.md#5-one-semantic-link-view) · [Current link-demand code](../../crates/tsllvm-backend/cpp/LinkDemand.inc)

Code placement follows one rule for the linked module. Program functions,
including runtime bodies inlined into them, are emitted ahead of runtime and
provider functions. The first ordinary program function starts on a 64-byte
line. Runtime functions that call program code directly, such as `main`,
into which the optimizer inlines the program's top level, follow the program
functions, each on its own 64-byte line. Functions that LLVM marks cold, in the program or the runtime, go to the
linker's unlikely text, which precedes ordinary text. A change to runtime code
that the program does not call therefore cannot move program code within its
cache lines. Measured performance differences then reflect code that changed,
not a shift in placement.
[Placement code](../../crates/tsllvm-backend/cpp/LlvmPipeline.cpp) · [Measurement](../../research/measurements.md#program-text-placement-2026-12-04)

On a portable Linux profile, initialize the completion provider lazily on
first reachable use. Try ring setup, inspect features and required opcodes,
and cache that decision per provider instance. Select the epoll and blocking
worker path when the needed operation is missing or the ring is disabled by
policy. The actual facility is the probe. Kernel version alone misses
backports, sandbox rules and per-handle limitations. Keep per-operation
fallbacks where a descriptor or mount cannot use the accelerated path. Only
retry after a failure that confirms the operation did not execute, and preserve
ordinary resource and permission errors from the operation. If a deployment guarantees the
operation and its policy prerequisites, link the direct path without a
selection probe, dispatch branch or fallback code. An API introduced at the
floor can still fail for a particular resource.
[liburing setup](https://github.com/axboe/liburing/blob/master/man/io_uring_setup.2) · [Opcode probe](https://man7.org/linux/man-pages/man3/io_uring_get_probe_ring.3.html) · [Linux ring policy](https://docs.kernel.org/admin-guide/sysctl/kernel.html#io-uring-disabled)

## Runtime boundary

Use small, internal C contracts for span allocation, wall and monotonic time,
entropy, completion submission and retirement, and thread parking or wakeup
when present. File, socket and process handles carry their native kind and
ownership. Keep Win32 handles and Winsock sockets distinct even when Node
exposes an integer descriptor. Pool state, kernel request structures and
readiness flags stay with their providers. Node-facing C code owns validation,
value conversion, JS object identity and error shape. Use target-resolved
symbols that can inline through bitcode. Optional provider selection can bind
at initialization. Embedded callbacks use a versioned host ABI and can link
directly when the host is part of the closed world.

| Current runtime usage | Contract boundary |
| --- | --- |
| `pthread` worker pool with Linux `eventfd` through epoll and Darwin user events through kqueue. Worker startup returns `ENOSYS` on other OSes. | Completion provider and optional blocking pool. Timers currently use `clock_gettime` and `nanosleep` when waiting without a provider. [Workers](../../runtime/core/tsllvm_host_workers.c) · [Timers](../../runtime/async/tsllvm_timers.c) |
| `unistd.h`, POSIX descriptor and directory calls, Linux `statx`, `environ`, `/proc/self/exe`, `getifaddrs`, `/proc` and `sysconf`. | Move OS calls behind the corresponding semantic family. Keep raw names, metadata, native error mapping and process entry data with the target adapter. [Filesystem](../../runtime/node/tsllvm_node_fs.c) · [Process](../../runtime/node/tsllvm_node_process.c) · [System info](../../runtime/node/tsllvm_node_os.c) |
| Linux `pthread_getattr_np` and ABI-specific register saves, POSIX clocks and resource metrics, `pthread_once` in ICU. | Publish roots independently of allocation. Use native once and stats only for providers that need them. [Roots](../../runtime/heap/tsllvm_heap_roots.c) · [Heap metrics](../../runtime/heap/tsllvm_heap_checkpoint.c) · [ICU](../../runtime/icu/tsllvm_icu_provider.c) |
| `mmap` and `mprotect` for dynamic RegExp, `dlopen` and `dlsym` for FFI and libffi callbacks, and Linux `getrandom` with a `/dev/urandom` fallback for Math seeding. | Separate executable memory, loader services and entropy. Keep those demands out of literal matchers, statically linked FFI calls and code that never needs randomness. [RegExp](../../runtime/regexp/tsllvm_regexp_native.c) · [FFI](../../runtime/ffi/tsllvm_ffi_calls.c) · [Math](../../runtime/numbers/tsllvm_math.c) |

The audit describes existing call sites. The following table selects providers
for future ports. A family is enabled one operation at a time after its Node
semantics are validated.

| Node family | Linux | macOS | Windows | Freestanding baseline |
| --- | --- | --- | --- | --- |
| `fs`, `path` | Descriptor calls including `openat` and `statx` where available. Ring for qualified async operations, pool for blocking metadata and unsupported mounts. Evaluate `copy_file_range` for copies and `splice`/`sendfile` for compatible stream paths. | Native descriptor calls, pool or dispatch for regular files. Evaluate `clonefile` for eligible copies. | Wide Win32 file APIs, overlapped reads/writes and IOCP, pool for blocking metadata. Evaluate `CopyFileExW` for copies. | Pure path operations available with explicit path flavor or profile default. `fs` requires host filesystem callbacks with the relevant semantics. |
| `net` | Ring or epoll with nonblocking sockets. Use native resolver services with blocking pool when needed. | Nonblocking sockets with kqueue. Offload blocking resolver calls. | Winsock with overlapped accept/connect/send/receive and IOCP. Evaluate `TransmitFile` for eligible file-to-socket paths. | Requires host sockets and completion callbacks. |
| Timers and time | vDSO-backed libc clocks where available, plus completion wait deadlines. | `mach_absolute_time` with timebase conversion (or the equivalent public nanosecond clock), plus kqueue deadlines. | `QueryPerformanceCounter` and IOCP wait deadlines, or a waitable timer where measurements justify it. | `setTimeout` and intervals require host monotonic time and wakeup. `Date.now` needs wall time. Pure JS jobs and clock-free immediates can run in the native dispatcher if the host admission profile supports them. |
| `process` | Native argv, environment, cwd, stdio and signals. Observe actual container and terminal state. | Native argv, environment, cwd, stdio and signals via libSystem. | Wide argv and environment, native cwd and stdio, Windows process and console control behavior. | No OS process identity, environment, cwd or signals. Expose host entry inputs and output through the declared ABI. |
| `child_process` | `posix_spawn` where suitable, native pipes and wait. Use pidfd for race-free identity and exit readiness where available. | `posix_spawn`, native pipes, kqueue process notification where valid, and wait/reap. | `CreateProcessW`, explicit inheritable handles, overlapped pipes and a registered wait that posts completion. | Unavailable without a process creation and supervision service. |
| `worker_threads` | Native threads and futex parking, eventfd or ring-integrated wakeup. Evaluate memfd for mapped backing stores where sharing or transfer benefits. | Native threads, `os_unfair_lock` for short critical sections and kqueue user wakeups. XNU's `__ulock` is useful prior art for parking. Use supported public interfaces for the deployment ABI. | Native threads, `WaitOnAddress`/`WakeByAddress*` for parking, IOCP posts for mailbox wakeups. | Unavailable on the single-threaded profile. Gate shared-memory operations on their actual semantic requirements, including waits. |
| `crypto` randomness | `getrandom` where guaranteed, with a secure provider appropriate to the older floor. | `SecRandomCopyBytes`. | `BCryptGenRandom` with the system-preferred RNG. | Requires a host CSPRNG. Deterministic test entropy stays in the test harness. |
| `os` | `uname`, affinity, `sysinfo`, interfaces and procfs where Node expects them. | `sysctl`, Mach host queries and `getifaddrs`. | Win32 system, memory and CPU queries, IP Helper interfaces. | Pure constants can come from the profile. OS queries require corresponding host services. |

On Windows, match Node's drive-relative and rooted paths, UNC and namespaced
prefixes, separators and per-drive cwd behavior. Use UTF-16 at the wide API
boundary, with Node's conversion rules at each JS string or Buffer entry. Keep
path handling distinct from console encoding and byte-mode pipes. Preserve
Windows environment key case rules, argv quoting, shell selection, inherited
handles, error fields and signal behavior. On Unix, preserve raw filename bytes
for Buffer paths. Copy and send accelerators must preserve flags, links,
metadata, short transfers and errors required by the particular operation.
[Node path](https://nodejs.org/download/release/v26.13.1/docs/api/path.html) · [Node fs](https://nodejs.org/download/release/v26.13.1/docs/api/fs.html) · [Node process](https://nodejs.org/download/release/v26.13.1/docs/api/process.html) · [Windows paths](https://learn.microsoft.com/en-us/windows/win32/fileio/naming-a-file) · [Win32 process creation](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-createprocessw)

Use epoll as the Linux readiness floor, kqueue on macOS and IOCP on Windows.
Evaluate dispatch work items for blocking macOS calls and dispatch workloops
where QoS or batching measurably helps. Keep scheduling on the isolate owner.
Landlock or seccomp can be opted into by a Linux deployment. Treat sandbox
availability and its effect on provider selection as profile inputs. Do not
silently weaken a requested restriction when setup fails.
[Linux epoll](https://man7.org/linux/man-pages/man7/epoll.7.html) · [Linux vDSO](https://man7.org/linux/man-pages/man7/vdso.7.html) · [pidfd](https://man7.org/linux/man-pages/man2/pidfd_open.2.html) · [Landlock](https://docs.kernel.org/userspace-api/landlock.html) · [Seccomp](https://docs.kernel.org/userspace-api/seccomp_filter.html) · [Apple kqueue](https://github.com/apple-oss-distributions/xnu/blob/main/bsd/man/man2/kqueue.2) · [clonefile](https://github.com/apple-oss-distributions/xnu/blob/main/bsd/man/man2/clonefile.2) · [Dispatch](https://developer.apple.com/documentation/dispatch) · [Unfair locks](https://developer.apple.com/documentation/os/os_unfair_lock) · [Mach clocks](https://developer.apple.com/documentation/kernel/mach) · [WaitOnAddress](https://learn.microsoft.com/en-us/windows/win32/api/synchapi/nf-synchapi-waitonaddress) · [Windows thread pool](https://learn.microsoft.com/en-us/windows/win32/procthread/thread-pools)

## Completion and ordering

Keep one dispatcher per isolate. Providers submit and harvest in native
batches and publish a result, request identity and generation, and an owned
buffer association. Embed native request storage when the layout permits.
There is no per-event portability object or second scheduler. Pure
synchronous programs link out provider initialization and the dispatcher.

| Provider | Admission and retirement |
| --- | --- |
| Linux ring / epoll | Harvest CQEs in batches. A readiness record permits an actual nonblocking operation, which may produce a partial result or require rearming. Workers publish into the same harvest window via eventfd. A cancel CQE does not retire the original request. |
| macOS kqueue | Drain readiness, process and wakeup events together where useful. Translate coalesced readiness to results only after doing the operation. Dispatch or pool threads publish native results via a wakeup. |
| Windows IOCP | Harvest overlapped results on the owner, including pool results posted to the port. Define exactly-once delivery for synchronous success, including handle modes that suppress a packet. `CancelIoEx` may race a normal result. Retain `OVERLAPPED` and buffers through terminal retirement. |
| Freestanding | The host submits results and drives a poll or pump entry with a supplied deadline/clock. Interrupt handlers or device callbacks publish native records. JS resumes only at owner checkpoints. A synchronous profile links neither adapter nor dispatcher if nothing demands either facility. |

The owner assigns admission generations and applies the
[Node eligibility rules](execution-substrate.md#4-residual-dispatcher-and-os-adapters)
at each API callback boundary. Per-resource order and logical liveness survive
different kernel batching. Closing a stream invalidates stale deliveries
before handle reuse while retained buffers remain valid until the kernel is
done. A referenced handle keeps the isolate alive according to Node's contract,
independent of that native retention. For example, an immediate and a
minimum-delay timer scheduled inside a controlled I/O callback must see the
immediate first, with the prescribed tick and Promise-job checkpoint before
either. Test startup in CJS and ESM, nested scopes, rejection delivery,
cancellation, close and `beforeExit` reentry. For independent completions or
deadline races, compare allowed traces under controlled stimuli. Host
timestamps and raw kernel delivery order do not define JS causality.
[Node Unix admission](https://github.com/nodejs/node/blob/v26.13.1/deps/uv/src/unix/core.c#L427-L483) · [Node Windows admission](https://github.com/nodejs/node/blob/v26.13.1/deps/uv/src/win/core.c#L701-L757) · [IOCP](https://learn.microsoft.com/en-us/windows/win32/fileio/i-o-completion-ports) · [Windows cancellation](https://learn.microsoft.com/en-us/windows/win32/fileio/canceling-pending-i-o-operations)

## Memory and executable pages

| Demand | Allocation policy |
| --- | --- |
| Statically private storage | Promote to SSA first. Use stack slots or a bounded lifetime region when identity, escape, reentry and suspension permit. A frame that outlives the stack owns its surviving slots. Release scratch and native request storage at its proven end of use. |
| Observable heap | Keep the non-moving, layout-driven mark-sweep baseline. Publish target-verified roots, starting with explicit roots for new ABIs. Trace suspended frames, pending native requests, external buffers and weak edges through the shared layout contract. Try non-atomic per-isolate RC and reuse only where measured and supported by ownership proofs. Preserve tracing for cycles and weak semantics. |
| Hosted spans | Use Linux mappings and `madvise`, Darwin `mach_vm`/mappings, or Windows `VirtualAlloc` reserve and commit. Guard stacks and selected regions where applicable. Treat address reservation, physical commitment, resident memory and configurable overcommit separately. Linux transparent huge pages or Windows large pages are opt-in candidates for measured large arenas. Keep small and short-lived allocations on ordinary pages. Windows large pages require privilege and have different commitment costs. |
| No virtual memory | Use caller-supplied or static aligned arenas with explicit limits. Use bounded scratch regions and reuse freed slots. Keep tracing in the arena when required by escaping cyclic graphs. Define exhaustion at the host boundary, and account for stack use without relying on guard faults or address-space tricks. |
| Generated code | Literal and proven constant RegExp work with AOT text. A computed pattern requires the target-native emitter and a permitted W^X code allocator. On Windows write through `VirtualAlloc`, seal with `VirtualProtect`, flush the instruction cache and publish the entry. Qualify control-flow and unwind requirements. On hardened macOS use the supported `MAP_JIT` policy and cache invalidation. A target without executable-page support diagnoses a reachable computed pattern without a finite AOT matcher set. |

Systems profiles add three compile-time policies, resolved through link demand. Each violation is a compile error naming the construct:

| Policy | Values |
|---|---|
| `alloc` | hosted GC, bounded arena, proven regions, none |
| `throw` | unwind, abort-on-uncaught |
| `isr` | no allocation, safepoint, throw or reentry |

Raw memory access goes through a `tsllvm:sys` intrinsic module, with no new syntax. The per-OS page layer, purge policy and leak rules are in [roadmap phases 1 and 6](roadmap.md) and [survey §6–7](../../research/05-survey.md).

[Native heap](../gc.md) · [Ownership research](../../research/verified/12-memory-runtime-and-papers.md#d3-memory-manager) · [RegExp design](regexp.md) · [Linux huge pages](https://docs.kernel.org/admin-guide/mm/transhuge.html) · [Linux overcommit](https://docs.kernel.org/mm/overcommit-accounting.html) · [Windows large pages](https://learn.microsoft.com/en-us/windows/win32/memory/large-page-support) · [VirtualProtect](https://learn.microsoft.com/en-us/windows/win32/api/memoryapi/nf-memoryapi-virtualprotect) · [Apple JIT policy](https://developer.apple.com/documentation/apple-silicon/porting-just-in-time-compilers-to-apple-silicon)

## Toolchain and distribution

| Target | Link and deployment |
| --- | --- |
| Linux glibc or musl | ELF and `ld.lld` via a target-configured driver. Default glibc to dynamic with a sysroot that enforces the symbol floor. Qualify musl static and static PIE separately. Qualify resolver, locale and dynamic FFI behavior for static profiles. |
| Android/bionic | ELF with NDK Clang, sysroot, API-level CRT/import stubs and `ld.lld`. Treat bionic and the Android deployment policy as distinct from a glibc Linux profile at the same kernel floor. |
| macOS | Mach-O and `ld64.lld` where SDK and linker features are qualified. Use the selected macOS SDK and deployment target, dynamic libSystem, dead stripping and platform signing where required. |
| Windows | COFF/PE and `lld-link` via the MSVC-compatible Clang driver. Start with the MSVC ABI, Windows SDK and dynamic UCRT plus required VC runtime components. MinGW-w64 with UCRT is a separate GNU ABI/toolchain profile with matching CRT objects and GNU-style driver/linker flags. Select and test static CRT linkage separately. Keep Windows system DLL imports. Verify TLS, unwind data and C exports, and keep allocator ownership on the allocating side of a DLL boundary. |
| Freestanding | Start with a 64-bit bare-metal ELF triple and `ld.lld`, a board linker script and startup object or embedder-provided entry. No libc. Use compiler-rt builtins for target compiler helpers and provide demanded C memory intrinsics and math implementations in runtime bitcode. No implicit TLS, pthread or host symbol imports. |

Profiles such as `x86_64-pc-windows-msvc`, `aarch64-pc-windows-msvc`,
`x86_64-unknown-linux-musl` and `aarch64-unknown-none` each carry their
own deployment floor, ABI and provider set.

Ship **one compiler binary per host**, embedding LLVM/MLIR and target runtime
bitcode for published profiles. Store C runtime modules by profile and facility
so a build only loads demanded modules. Embed compatible standalone providers
where distribution permits, and identify SDKs, CRTs and import libraries through
the target sysroot. For other qualified combinations reuse the existing
bundled-source, Clang 23 cross-compile path and cache. Key the cache by compiler
and runtime ABI, target data layout, libc/sysroot inputs, deployment floors,
CPU features, capabilities and build options. Reject mismatched bitcode and
libraries before linking. Cross compilation selects the target's startup,
exports, libraries and package conditions independently of the build host.
[Current product and cross-compile path](../product.md#linking) · [Clang cross-compilation](https://clang.llvm.org/docs/CrossCompilation.html) · [LLD](https://lld.llvm.org/) · [Android NDK toolchains](https://android.googlesource.com/platform/ndk/+/master/docs/BuildSystemMaintainers.md) · [Universal CRT](https://learn.microsoft.com/en-us/cpp/porting/upgrade-your-code-to-the-universal-crt) · [MinGW-w64 toolchains](https://www.mingw-w64.org/downloads/) · [compiler-rt builtins](https://compiler-rt.llvm.org/)

## Release gates and sequence

| Gate | Evidence |
| --- | --- |
| Hosted correctness | Run the pinned Node oracle and compiled fixture on the same Ubuntu, macOS or Windows runner and profile. Compare stdout, stderr and exit status byte for byte for deterministic cases. Control cwd, locale, fixtures, time inputs and readiness where applicable. Cover Windows path/encoding/errors, cancellation, liveness, weak edges, corpus packages and the Test262 ratchet. Exercise oldest supported floors plus newer kernels. |
| Cross and embedded | Use QEMU user mode for foreign-architecture userspace smoke tests where supported. Use full system guests for kernel floors and policy, including forced ring-off or older kernels. Use a freestanding emulator with deterministic host callbacks, arena exhaustion tests and import inspection. Compare language traces to pinned Node on a hosted runner. Cover hardware timing and OS-specific semantics on native runners. |
| Pay for use and speed | Add e2e and FileCheck for enabled and rejected operations, direct versus probed capabilities, and native provider fallback. Check artifact imports and symbols for absence of unused facilities in allocation-free synchronous and literal-only RegExp controls. Gate stripped size by profile, and measure startup, allocation/commit and RSS, syscall counts, I/O throughput and tail latency on comparable runners. Establish per-profile noise bands and baselines before enforcing time thresholds. Compare identical, conformant workloads with Node, Bun and applicable JS AOT peers, with native C/Rust/Zig references for kernel-bound tests. |

| Phase | Exit condition |
| --- | --- |
| 1. Windows x64 | Use PE/MSVC as the forcing function. Bring up entry, target ABI and portable roots, then path/process/stdio and synchronous filesystem operations. Qualify timers and IOCP on controlled async filesystem fixtures. Keep Linux difftests and size controls green during extraction. Enable the remaining hosted operations as their semantic tests land. |
| 2. Windows ARM64 | Reuse host APIs and qualify native calling convention, TLS, unwind, atomics, cache coherency and emitter support on ARM64. Measure on native hardware before enabling accelerated variants. |
| 3. musl static | Qualify ELF static startup, resolver and locale behavior, build and redistribution inputs, and provider selection across old and current kernels. Exercise ring enabled and blocked. |
| 4. Freestanding | Bring up a single-threaded, no-VM arena and host callback profile. Check pure JS semantics, roots and bounded memory. Enable I/O, clock and entropy only through tested host contracts. |

The Windows-first sequence is for extracting the cross-platform contract.
[Original Linux provider delivery](execution-substrate.md#completion-providers)
continues to establish the existing Node admission baseline. macOS and bionic
can qualify separate profiles using the same boundary after the Windows
contract is exercised.

| Risk | Response |
| --- | --- |
| A general purpose OS layer adds dispatch overhead or carries unused services | Check native IR, imports and size on minimal programs, and keep semantic families and provider modules independently linkable. |
| Faster I/O changes observable ordering or frees storage during cancellation | Gate each operation on an admission trace, delayed completion, close/reuse and exactly-once retirement tests. |
| ABI assumptions corrupt roots, addresses, FFI or generated code | Require ABI and encoding tests, explicit root coverage and W^X/entitlement checks before enabling collection or dynamic machine code. |
| Toolchain floor, SDK licensing or packaging makes an artifact undeployable | Verify symbol/import floors and sysroot provenance. Build against redistributable inputs or require the user's SDK. |
| Arena exhaustion or hardware/provider variance hides regressions | Use bounded workloads and deterministic callbacks in emulation, and qualify performance and provider policy on representative native hosts. |

## Prior art

| Source | What informs this design |
| --- | --- |
| [Zig std.Io](https://ziglang.org/download/0.16.0/release-notes.html) and [libxev](https://github.com/mitchellh/libxev) | Native backends can exploit rings, readiness and dispatch independently. Compare their batching and system-call costs before choosing fast paths. |
| [Rust std platform code](https://github.com/rust-lang/rust/tree/master/library/std/src/sys), [mio backends](https://github.com/tokio-rs/mio/tree/master/src/sys) and [Go netpoll](https://go.dev/src/runtime/netpoll.go) | Study target-specific handle ownership, readiness-to-operation transitions, parking and wakeups. tsllvm's owner and admission semantics come from Node. |
| [Bun event loop](https://github.com/oven-sh/bun/blob/main/src/jsc/event_loop.rs), [Deno Tokio integration](https://github.com/denoland/deno/blob/main/Cargo.toml) and [Tokio runtime](https://github.com/tokio-rs/tokio/tree/master/tokio/src/runtime) | Compare host integration, batching and blocking pools. Keep runtime and engine costs visible in comparative measurements. |
| [Shokado library host interface](https://shokado.org/library.html) | Caller-supplied memory, randomness and I/O show how a freestanding core can expose a small callback contract. |
| [Porffor](https://github.com/CanadaHonk/porffor), [Perry](https://github.com/PerryTS/perry) and [verified JS AOT survey](../../research/verified/10-js-ts-projects.md) | Compare native artifact size, startup and allocation with equivalent observable behavior. Track unsupported cases separately from benchmark results. |
