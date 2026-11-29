# tsllvm: the end-state product

What all the milestones add up to. This is a target, not the current state: what exists today is marked **(now)**.

## A compiler driver like `rustc` / `zig build-exe`

One self-contained binary, `tsllvm`, that turns JS/TS into native machine code. Every pipeline stage can be inspected and tuned.

```sh
tsllvm build src/main.ts -o app                       # (now) native executable, -O2
tsllvm build src/main.ts -O3 --target aarch64-unknown-linux-gnu -C target-cpu=neoverse-v2
tsllvm build lib.ts --kind staticlib -o libfoo.a      # JS/TS exported with the C ABI
tsllvm build lib.ts --kind cdylib -o libfoo.so
tsllvm run script.js                                  # (now) build to a temp exe and run it
```

### Output kinds and emission

| Flag | Meaning |
|---|---|
| `--kind exe\|staticlib\|cdylib\|obj` | final artifact. `staticlib`/`cdylib` export functions marked for C (see FFI) |
| `--emit=ast,dyn,mlir-llvm,llvm-ir,llvm-bc,asm,obj,exe` | stop after any stage, or keep several (`--emit=llvm-ir,exe`) |
| `--keep-temps DIR` | (now) keep `program.mlir`, `program.ll` and `program.o` |

### Per-stage control

| Flag | Stage |
|---|---|
| `-O0…-O3`, `-Os`, `-Oz` | (now: `-O0…-O3`) pipeline level for the whole build |
| `--pipeline='builtin.module(…)'` | replace the MLIR pass pipeline (canonicalize, mem2reg, specialization, ownership, lowering) |
| `-Xmlir <flag>` | MLIR options, e.g. `--mlir-print-ir-after-all`, `--mlir-timing` |
| `-Xllvm <flag>` | LLVM `cl::opt`s, e.g. `-inline-threshold=500` |
| `-C target-cpu=…`, `-C target-feature=+avx2,…`, `--target <triple>` | code generation |
| `-C value-encoding=nanbox\|jsc` | (now) boxed value layout. Defaults to `nanbox` |
| `-C relocation-model=pic\|static`, `-C code-model=…` | object format |
| `--print=passes\|ir-stats\|layout` | introspection |
| `--time-passes`, `--remarks=inline,…` | profiling the compiler and optimizer remarks |

### Linking

| Flag | Meaning |
|---|---|
| `--linker <path>`, `-Xlinker <arg>`, `--link-arg <arg>` | choose and drive the linker (default: `cc`; `lld` when available) |
| `-L <dir>`, `-l <lib>`, `-l static=<lib>`, `-l dylib=<lib>` | native libraries |
| `--static` / `--dynamic`, `--pie` / `--no-pie` | how the executable is linked |
| `--lto=off\|thin\|full` | whole-program optimization across JS modules, the runtime and native bitcode inputs |
| `--gc-sections`, `--icf`, `--strip=debuginfo\|symbols` | pruning and size |
| `--runtime=…` | link profile for the runtime (e.g. without console formatting, or without the cycle collector) |

Dead-code elimination is layered:
1. Module-graph tree shaking in the front end.
2. Internalization: only `main`, or the exported C symbols, stay visible **(now)**.
3. LLVM GlobalDCE.
4. Linker `--gc-sections`.

The runtime is linked as bitcode, so the parts a program doesn't use vanish **(now)**.

## C ABI interop through `node:ffi`

Node 26.1 added an experimental `node:ffi` (`dlopen(path, definitions)`, signature objects like `{ arguments: ['int32','int32'], return: 'int32' }`, `ffi.types`, and pointer and memory helpers such as `getInt32` and `toBuffer`). tsllvm treats exactly that API as the source-level FFI, so the same program runs unchanged under Node. When everything is known at build time, the calls become **direct native calls with no libffi**:

```ts
import { dlopen, suffix } from 'node:ffi';
const { functions } = dlopen(`libm.${suffix}`, {
  cos: { arguments: ['float64'], return: 'float64' },
});
functions.cos(0); // compiled to: unbox f64 → call cos → box
```

| Case | What tsllvm emits |
|---|---|
| Literal path and literal signatures, `--ffi=static` | an `extern` declaration plus `-l` at link time, a direct C-ABI call, inlinable under LTO with native bitcode |
| `--ffi=dynamic` | the same call through the normal dynamic linker (`DT_NEEDED`) |
| `--ffi=dlopen` (the default, which matches Node's semantics) | `dlopen`/`dlsym` once at first use, then a typed call through a function pointer. The signature is still known statically, so no generic trampoline is needed |
| Signatures computed at runtime | a generic call path. This is like `eval` in that it's compiled when it can be resolved, otherwise it's a clear error until a generic thunk exists |
| `function` arguments (callbacks) | a generated C-ABI trampoline that enters the compiled JS closure |
| Memory helpers (`getInt32`, `setFloat64`, `toBuffer`, …) | plain loads, stores and views |

Exporting goes the other way. In a `staticlib`/`cdylib`, exported functions with C-representable TypeScript signatures (`number` as f64 or an explicit `int32` via an annotation, pointers, buffers) get C symbols plus a generated header (`--emit=h`). The TypeScript types are checked at that boundary, which is the one place they are contracts rather than hints.

## Building tsllvm itself

- The front end and driver are Rust, so the release profile uses `lto = "fat"`, `codegen-units = 1`, `panic = "abort"`, and optionally PGO/BOLT on the compiler binary.
- The backend is C++ against LLVM/MLIR 23, statically linked into the release binary so `tsllvm` is a single file.
- The runtime ships inside the binary as bitcode **(now)**.
- Which language goes where is decided by what each part needs from LLVM (`docs/building.md`, "Which language for what").

## First-class functions and closures (now)

Ordinary function expressions, arrows and supported function declarations can
be passed, returned and called as values. Calls to known, unreassigned
declarations are direct. Missing arguments are `undefined` and excess
arguments are evaluated before the call. Parameters must be simple identifiers.

Each function object has a native entry point, an environment, and name and
arity metadata. Captures copy values when the binding cannot change or be
observed before initialization. Shared bindings that can change use cells.
A classic `for (let …)` creates new bindings before the first test and
before each update. Reads through a captured lexical binding enforce the
temporal dead zone.

Function properties (including `.name` and `.length`), `new`, `this`, the
`arguments` object, default/rest/destructured parameters, async functions
and generators are unsupported. Heap allocations for function objects and
cells live until process exit. Reclamation comes with the heap milestone.
