# Architecture

## Goal

Compile TypeScript and ECMAScript 2026 programs into native binaries while
preserving ECMAScript and Node.js observable behavior. Source syntax and APIs
remain standard. Object layouts, calling conventions, scheduling, memory
management, and generated algorithms are implementation details and may differ
completely from existing JavaScript engines.

The current direct AST-to-LLVM implementation is a legacy prototype. Its fast
paths are useful experiments, but its restricted value model is not the
semantic base for the production compiler.

## Rules

1. Correct generic ECMAScript semantics exist before specialization.
2. TypeScript annotations are optimization evidence, not runtime guarantees.
3. OXC AST nodes never reach LLVM code generation in the target pipeline.
4. Every optimization has a fallback or a proof that no fallback is needed.
5. Internal architecture has no permanent constraint beyond safety and
   measured results. Runtime components, external libraries, generated code,
   interpretation, and memory-management strategies must earn their binary
   size, CPU, RAM, startup, and compile-time costs.
6. Compatibility is defined by observable results, errors, property behavior,
   scheduling order, and host APIs, not by matching another engine internally.
7. Test262, Node's tests, differential tests, fuzzing, safety checks, and
   performance measurements gate claims and optimizations.

## Target pipeline

```text
source loader
  -> OXC parse once
  -> resolved HIR with stable IDs
  -> ECMAScript module linking
  -> semantic CFG/SSA IR
  -> type, effect, escape, shape, and call-target analysis
  -> guarded specialization and function cloning
  -> representation-selected low-level IR
  -> LLVM IR
  -> native object and package image
```

Dynamic source paths such as `eval`, `Function`, dynamic import, `vm`, and REPL
evaluation need a runtime compilation path when they cannot be resolved ahead
of time. A compact bytecode interpreter is one candidate, but it should only be
linked when required and must be compared against native compilation and other
fallback designs.

## Semantic values

The semantic value model must distinguish every observable ECMAScript state,
including `undefined`, `null`, booleans, numbers with `-0` and NaN behavior,
strings, symbols, BigInts, objects, functions, holes, absent properties, and
the lexical TDZ sentinel.

The compiler separately tracks machine representations such as tagged values,
`i32`, `f64`, booleans, heap references, known strings, and known shapes. A
merge may widen to a tagged value. Proven paths remain unboxed.

Arrays are ordinary ECMAScript objects with runtime element-mode transitions:
packed or holey `i32`, `f64`, tagged, and sparse storage. Mixed values trigger
a transition rather than a compile error.

Strings implement UTF-16 language semantics. The runtime may use one-byte and
two-byte flat strings, ropes, slices, and interned property atoms internally.
UTF-8 remains an I/O encoding, not the definition of string indexing.

## Objects and calls

Objects have a GC header and shape/prototype metadata. Shapes describe property
keys, attributes, offsets, indexed storage, transitions, and invalidation
state. Dictionary objects handle deletion, computed properties, and highly
dynamic mutation.

Functions may have specialized entries for proven representations and shapes.
Call sites use direct unboxed calls when proven and guarded calls when
speculative. Generic tagged entries are emitted only where dynamic callers or
fallbacks require them. Closed-world code should not pay for an unused generic
ABI.

Prototype lookup, accessors, proxies, coercion, and iteration can execute user
code and throw. The semantic IR therefore models normal and exceptional edges
explicitly. Static may-throw analysis removes edges only when proven safe.

## Completion and suspension

One completion model covers normal values, returns, throws, labeled breaks,
continues, and suspension. `try`/`finally`, explicit resource management,
generators, async functions, and async generators lower through this shared
model rather than independent control-flow implementations.

Suspending functions use heap activation records containing resume state,
spilled locals, pending completion, and scheduling metadata. Promise values and
thrown payloads are generic ECMAScript values.

## Native scheduling and I/O

There is no requirement for a conventional event-loop implementation. The
compiler may execute, fuse, reorder, or erase internal scheduling operations
when ECMAScript and Node.js ordering remains unchanged.

Programs that need asynchronous host work use a scheduler selected for the
target and workload. A project-owned Rust implementation can call operating
system facilities directly:

- Linux: `io_uring` where suitable, with `epoll` and direct syscall fallbacks.
- BSD and macOS: `kqueue`.
- Windows: IOCP.

An external I/O library remains an option if measurements show that its
compatibility or performance justifies the linked code. Whole-program pruning
must remove unused backends and services.

The selected scheduler reproduces observable Node phases, microtask checkpoints,
`process.nextTick` priority, timer ordering, cancellation, ref/unref behavior,
and async context propagation. It does not need to share libuv's data
structures or control flow.

## Memory management

Memory management is selected from program facts. Proven lifetimes can use
registers, scalar replacement, stack storage, regions, arenas, ownership, or
reference counting. Dynamic object graphs may use a precise collector.
Weak references, ephemerons, finalization, native handles, and external-memory
accounting must remain spec-correct regardless of the selected strategy.

A collector, when needed, should be feature-linked and may use a nursery,
old-generation tracing, remembered sets, and precise roots through LLVM
statepoints or stack maps. Programs proven not to need it should carry no GC
state, barriers, or safepoints.

Escape analysis may scalar-replace or stack-allocate semantic objects only when
identity, reflection, weak references, finalizers, native calls, and suspension
cannot expose the allocation.

## Node.js compatibility

The ECMAScript runtime does not depend on Node support. Node layers sit above
it and provide module loading, core modules, native platform bindings, event
ordering, workers, inspector support, and N-API handles.

N-API compatibility is a concrete target. Binary compatibility with arbitrary
addons compiled against V8's private C++ ABI is not a realistic compatibility
claim unless that ABI is separately implemented.

## Ownership boundaries

The target workspace is split by phase and runtime responsibility:

```text
crates/
  driver/            source orchestration and diagnostics
  hir/               resolved syntax and stable IDs
  resolver/          scopes, bindings, captures, labels, early errors
  modules/           ESM and CommonJS records, linking, evaluation
  js-ir/             semantic operations and completion edges
  analysis/          immutable facts keyed by IR IDs
  specialize/        guarded cloning and representation selection
  llvm-backend/      low-level IR to LLVM only
  bytecode/          dynamic-code format and verifier
  interpreter/       dynamic-code and generic fallback execution
  runtime-core/      values, objects, functions, realms, exceptions
  runtime-memory/    selectable ownership, regions, tracing, weak references
  runtime-platform/  schedulers and OS or library I/O backends
  node-loader/       Node module resolution and caches
  node-builtins/     Node-compatible modules and native bindings
  node-napi/         stable native addon handles
  test-runner/       Test262, Node, differential, and stress runners
```

The parser adapter owns OXC. The LLVM backend never imports OXC. Runtime core
never depends on Node. Analyses return immutable facts instead of mutating a
compiler-wide state bag.

## Migration

1. Freeze feature growth in the direct AST-to-LLVM backend and retain its tests
   as legacy regression tests.
2. Make workspace tests deterministic and record compiler time, peak RSS,
   binary size, startup, runtime throughput, and runtime peak RSS.
3. Build resolved HIR and remove unsafe raw AST pointer graphs.
4. Implement generic values, objects, strings, arrays, calls, and exceptions in
   an isolate-owned runtime.
5. Add semantic IR with a verifier and textual snapshots, then lower the
   existing tests through it.
6. Add selectable memory management and stress every tracing configuration.
7. Unify async and generator lowering through resumable activations.
8. Add guarded native specialization and port useful legacy fast paths.
9. Implement cyclic ESM, CommonJS, dynamic code, and package resolution.
10. Add the native Node platform and expand real-package compatibility.

No feature is complete because one example passes. Completion requires the
relevant conformance tests, generic and optimized differential equivalence,
memory-safety checks, and measured performance.
