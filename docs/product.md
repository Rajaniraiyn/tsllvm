# tsllvm: the end-state product

What all the milestones add up to. This is a target, not the current state: what exists today is marked **(now)**.

## A compiler driver like `rustc` / `zig build-exe`

One release compiler binary, `tsllvm`, turns JS/TS into native machine code with embedded LLVM, MLIR and host runtime bitcode. Linking executables uses a system compiler driver. The Linux release also embeds the native RegExp frontend for its host ABI.

```sh
tsllvm build src/main.ts -o app                       # (now) native executable, -O2
tsllvm build src/main.ts -O3 --kind=object --target aarch64-linux-gnu \
  --sysroot=/path/to/aarch64/sysroot -C target-cpu=neoverse-v2
tsllvm build lib.mts --kind staticlib -o libfoo.a     # (now) archive and libfoo.h
tsllvm build lib.mts --kind dylib -o libfoo.so        # (now) shared library and libfoo.h
tsllvm run script.js                                  # (now) build to a temp exe and run it
tsllvm check src/main.ts                              # (now) resolve modules and check front-end compilation
```

### Output kinds and emission

| Flag | Meaning |
|---|---|
| `--kind exe\|object` | **(now)** default artifact when `--emit` is omitted. The default kind is `exe`. `obj` is an alias for `object`. |
| `--kind staticlib\|dylib` | **(now)** native C library with generated header. `cdylib` is an alias for `dylib`. See [C exports](#c-exports). |
| `--emit=tokens,ast,dyn,mlir-llvm,llvm-ir,bc,asm,obj,exe` | **(now)** write any combination of stages. `llvm-bc` and `object` are aliases for `bc` and `obj`. Library kinds also support `--emit=h` and an emission matching the kind. |
| `--keep-temps DIR` | **(now)** save completed stages under a private directory created inside `DIR`. The driver prints the path and retains it after failure. |
| `-v` | **(now)** show build stages, runtime compilation and the link command on stderr |

With one emission, `-o` gives the exact filename. With multiple emissions it
gives a base path. When `-o` is omitted the base is the input stem in the current
directory, prefixed with `lib` for a library kind. The suffixes are `.tokens.json`, `.ast.json`, `.mlir`, `.llvm.mlir`,
`.ll`, `.bc`, `.s`, `.o` and `.exe`, respectively. The source views include
UTF-8 byte offsets. The AST uses ESTree with TypeScript extensions when applicable.
A build that requests only source views checks the entry file and stops before
module resolution or code generation. `-o -` writes a single non-linked artifact to stdout.
For example, `tsllvm build hello.js --emit=llvm-ir,exe -o app` writes `app.ll` and
`app.exe`. LLVM IR and bitcode include the linked, optimized runtime. Request
`--emit=mlir-llvm` for the result of MLIR lowering alone.

`run` accepts build options before the input. `-o`, `--kind`, `--emit`, and
`--archiver` are specific to `build`. Arguments after the file go to the compiled program. The compiler
uses exit status 1 for compilation or link failures and 2 for usage and
driver I/O errors. Source diagnostics report the file, 1-based line and
UTF-8 byte column, and a diagnostic code.

Use `tsllvm check FILE` to resolve the module graph and diagnose syntax, early
errors, and unsupported front-end constructs. It creates no artifacts and does
not run MLIR, LLVM, or the system linker. The `parse` command checks syntax
and early errors without resolving dependencies.

Run `tsllvm <command> --help` for the available options, including the
code generation option registry in `tsllvm build --help`. Load shell completions
with `source <(tsllvm completions bash)` in Bash or
`tsllvm completions fish | source` in Fish. In Zsh, run
`source <(tsllvm completions zsh)` after initializing completions with `compinit`.

### Per-stage control

| Flag | Stage |
|---|---|
| `-O0…-O3`, `-Os`, `-Oz` | **(now)** LLVM IR and native code optimization. Default `-O2`. |
| `-g`, `-C debuginfo=0\|1\|2` | **(now)** source debug information. 0 (default) emits none, 1 emits line tables, and 2 (also `-g`) enables full LLVM debug scopes. JS/TS variable and type information is pending. |
| `--pipeline='builtin.module(…)'` | **(now)** replace the MLIR pass pipeline. It must lower to LLVM dialect, running `tsllvm-split-suspensions` before `tsllvm-lower-to-llvm` when the program suspends; `-C value-encoding` sets that pass's `value-encoding` option. The default is `builtin.module(canonicalize,tsllvm-split-suspensions,tsllvm-localize-entry-slots,mem2reg,canonicalize,cse,tsllvm-lower-to-llvm)`. |
| `-Xmlir <flag>` | **(now)** MLIR options such as `--mlir-print-ir-after-all`, `--mlir-timing` |
| `-Xllvm <flag>` | **(now)** LLVM options such as `-inline-threshold=500`. Repeat `-Xllvm` or `-Xmlir` for each downstream argument. |
| `-C target-cpu=…`, `-C target-feature=+avx2,…`, `--target <triple>` | **(now)** code generation |
| `-C value-encoding=nanbox\|jsc` | **(now)** boxed value layout. Defaults to `nanbox`. |
| `-C keep-builtins=reachable\|all` | **(now)** retain built-ins based on whole-program reachability. Defaults to `reachable`. Force `all` to retain the complete runtime path for any reachable materialization or dispatch. |
| `-C stable-own-data=on\|off` | **(now)** reuse dominating snapshots of fixed own data properties on nonextensible ordinary objects. Defaults to `on`. |
| `-C relocation-model=pic\|static`, `-C code-model=…` | **(now)** target-specific code generation |
| `--print=passes` | **(now)** list the MLIR and LLVM optimization pipelines reached by the build on stderr |
| `--print=size` | **(now)** report the size in bytes of each published artifact on stderr |
| `--print=specialization` | **(now)** one JSON line on stderr: per runtime entry point, how many program call sites LLVM inlined or deleted, left on a cold guard or exception path, or left general, with the blocker for each general site, plus optimization remark counts per pass ([census](../research/measurements.md#specialization-census)) |
| `--time-passes` | **(now)** report MLIR and LLVM pass timings |
| `--print=ir-stats\|layout`, `--remarks=inline,…` | further introspection and optimizer remarks |
| `-C intl-locales=all\|LOCALES` | **(now)** select a prepared service data profile for the Linux x86-64 ICU provider. The default is `en-US` for fixed en-US paths and `all` for dynamically selected locales. See [provider setup](building.md#icu-oracle-data). |

Generated x86-64 code targets x86-64-v2 by default. Use
`-C target-cpu=x86-64` for deployments that require the original SSE2 baseline.

### Linking

| Flag | Meaning |
|---|---|
| `--linker <path>`, `--link-arg <arg>`, `-Xlinker <arg>` | **(now)** select a C compiler driver (default `cc`, overridable via `TSLLVM_CC`), pass it an argument, or forward an argument to its native linker |

LLVM enables SLP vectorization and loop interleaving at `-O2`, `-O3`,
`-Os`, and `-Oz`. Automatic loop vectorization uses the same levels
except `-Oz`. To isolate one of these optimizations, pass
`-Xllvm -tsllvm-slp-vectorize=false`, `-Xllvm -tsllvm-loop-vectorize=false`,
or `-Xllvm -tsllvm-loop-interleave=false`.
| `-L <dir>`, `-l <lib>`, `-l static=<lib>`, `-l dylib=<lib>` | **(now)** native library search and linking. The qualified forms select `libNAME.a` or `libNAME.so` using GNU-compatible linker flags. |
| `--ffi-link <path>` | **(now)** use native linker inputs for literal `node:ffi` opens matching this path; module inputs only, rejected with `--script` |
| `--static` / `--dynamic`, `--pie` / `--no-pie` | **(now)** executable link mode. `--static --pie` selects `-static-pie`. `--dynamic` restores the default executable link mode. macOS uses dynamic linking. |
| `--runtime-link=auto\|bitcode\|precompiled` | **(now)** choose the runtime link mode. Precompiled mode applies to ordinary Linux host executables at `-O0` or `-O2`. |
| `--gc-sections`, `--strip` | **(now)** split functions/data into sections, prune unused sections at link time, or strip symbols from the executable |
| `--lto=off\|thin\|full` | whole-program optimization across JS modules, the runtime and native bitcode inputs |
| `--icf`, `--strip=debuginfo\|symbols` | further linker folding and configurable stripping. Default executable and shared library links omit DWARF unless debug information is requested. |
| `--runtime=…` | link profile for the runtime (e.g. without console formatting, or without the cycle collector) |

Optimized native builds default to embedded runtime bitcode. Ordinary host
Linux executables at `-O0` use the precompiled runtime object. The driver can
select runtime link mode explicitly. See [Building](building.md) for the
conformance runner defaults. Foreign builds can emit objects
for registered LLVM targets that support object emission and the runtime's
64-bit ABI. The driver compiles the bundled C runtime for the requested triple
with Clang 23 (`TSLLVM_CLANG` or `clang-23` on PATH), using target libc headers
from the toolchain or `--sysroot`. On-demand compilation lets the caller select
the target and libc without shipping a fixed set of runtime builds. The driver
reuses bitcode under `$XDG_CACHE_HOME/tsllvm/runtime-v1` (default
`~/.cache/tsllvm/runtime-v1`) after checking the Clang version and preprocessing
against the selected headers. The backend validates the runtime’s target triple
and data layout before lowering. For a
foreign executable, use `--linker` or `TSLLVM_CC` to select a suitably configured
compiler driver, and supply its sysroot and any additional link flags. The
driver forwards the target automatically to `clang` and versioned `clang-*`
linkers. For other generic drivers, forward the target using `--link-arg`. With an AArch64 sysroot and cross compiler installed:

```sh
tsllvm build hello.js --kind=obj --target=aarch64-linux-gnu --sysroot=/path/to/sysroot
tsllvm build hello.js --target=aarch64-linux-gnu --sysroot=/path/to/sysroot \
  --linker=aarch64-linux-gnu-gcc -o hello
```

For musl, use a sysroot with musl headers and a matching linker driver, such
as `musl-gcc` for the host architecture. Request `--static` to omit the dynamic
loader. On macOS, use the target SDK as `--sysroot`. The linker uses the
version in the runtime target triple by default. Set `MACOSX_DEPLOYMENT_TARGET`
to select an explicit linker deployment target. Mach-O section pruning
uses the linker's `-dead_strip`.

Dead-code elimination is layered:
1. Module-graph tree shaking in the front end.
2. Internalization: only `main`, or the exported C symbols, stay visible **(now)**.
3. LLVM GlobalDCE.
4. Linker `--gc-sections` **(now)**.

In bitcode mode, program reachability and LLVM dead-code elimination remove
unused runtime code **(now)**.

## Native built-ins

Number coercion, decimal `parseInt`, `parseFloat`, and JSON number parsing use
the same native decimal converter after applying their own grammars. The
Clinger path covers up to 15 significant digits and a net decimal exponent
from −22 to 22. Whole-runtime linking can retain the fast_float bitcode for
dynamic inputs to explicit decimal parsing entry points. Other inputs that
need more precision use the runtime's compact `strtod` path.

On x86-64 and AArch64 Linux, computed RegExp patterns are compiled to
native machine code inside the executable. A `--static` build runs without
the compiler's LLVM, MLIR or other shared libraries. AOT literals and
runtime patterns share the parser, Unicode data and matcher graph.
See [Building](building.md) for linking a foreign target.

Built-ins such as console, Math, String methods, JSON and Node modules use
native implementations. Compiler intrinsics carry the semantic knowledge
needed to fold constants, specialize for known values and eliminate dead code.
C runtime implementations compile to bitcode with Clang 23 and can inline
into the caller. The host layer owns I/O and other platform interactions.
The original Math min, max, round, sign, fround, imul and clz32 methods
can lower directly to native scalar operations after ordered Number
coercion. Calls through a replaced Math property retain the ordinary
lookup and call path.
The shared binary64 formatter writes safe integers directly in fixed notation
and uses Ryu's small tables for other shortest round-trip conversions. It
applies JavaScript notation rules for console folding, runtime string
conversion, JSON serialization and shortest exponential output.
On Linux, `Math.random()` gets its initial seed from `getrandom`. It falls back
to `/dev/urandom` when the call is unavailable or fails.

DataView uses unaligned native accesses with byte swaps for 16-, 32- and
64-bit elements. TypedArray fill and search use native loops selected by
storage width or element kind after the required coercion and bounds checks.
The single-isolate Atomics namespace supports all data operations,
`isLockFree`, `pause`, `wait`, `waitAsync` and `notify`. Data operations
use sequentially consistent native atomics. `wait` can block the main
thread. `notify` wakes same-isolate asynchronous waiters in registration
order by shared backing store and byte offset. Asynchronous wait deadlines
use the native dispatcher and allow the process to exit while a wait is
pending.

String `indexOf` and `includes` scan for the first UTF-16 code unit and
compare the remaining units at each candidate.

The global `TextEncoder` encodes UTF-16 strings as UTF-8. `encode()`
returns a new Uint8Array. `encodeInto()` writes complete code points into
the supplied Uint8Array view and returns the code units read and bytes
written. An unpaired surrogate encodes as U+FFFD. Host builds reach simdutf
through the native realm binding, which remains replaceable.

The global `TextDecoder` decodes UTF-8 from ArrayBuffers and their views,
including DataView. It supports fatal decoding, BOM retention and streaming.
A streaming call keeps only an unfinished UTF-8 suffix and the stream's
BOM state. A recognized constructor call requires an omitted label,
`undefined`, or a literal UTF-8 label, including the standard aliases.

The `node:tty` module exposes `isatty(fd)` through CommonJS and ESM.
It queries the host for numeric, nonnegative signed 32-bit descriptors.

The `node:perf_hooks` module shares the original global `performance`
object. Its `now()` method measures monotonic elapsed time in milliseconds
and `timeOrigin` reports the corresponding Unix epoch timestamp.

Under the default Node profile, a closed-world `typeof` probe can observe
the known type of a host global without using its value. Boolean literal
conditions skip lowering unreachable arms. A reachable use of an
unsupported global still reports the construct at compile time.

`Buffer.allocUnsafe` and `Buffer.allocUnsafeSlow` support the optional
power-of-two alignment argument. Small `allocUnsafe` allocations share the
Buffer pool. `allocUnsafeSlow` uses a separate backing store. Fresh backing
stores use zeroed native memory.

The synchronous UTF-8 `node:fs` whole-file read uses a regular file's size
as an allocation hint after its initial reads. It reads through EOF.

Choose C, C++ or Rust based on how the component integrates and optimizes.
Use C for the bitcode runtime and C++ for MLIR and LLVM passes. Native C++
can also participate in program LTO when built with Clang 23 and an
appropriate ABI. Rust works well in the frontend. Bitcode produced by Rust
or another LLVM version cannot share the program's LLVM 23 LTO pipeline.

Direct calls to the global console support `log`, `info`, `debug`, `error`,
`warn`, `assert`, `count`, `countReset`, `group`, `groupCollapsed` and
`groupEnd` for primitive arguments. The compiler uses the runtime's formatter
for constant lines. Set `fold-console=false` on the
`tsllvm-lower-to-llvm`pass to exercise the runtime path for constant calls.
Runtime calls use caller-owned arguments and write
complete records to stdout or stderr in call order. Group indentation is two
spaces per level, including after embedded newlines. Counters and group
indentation belong to the running console. A missing count label queues a
process warning whose prefix includes the process ID.

Console formatting targets the default uncolored output on blocking streams.
TTY colors, Node warning stack traces and warning redirection require more of
the host. `console.trace` requires Node-compatible stack frames, and
`console.time`, `console.timeLog` and `console.timeEnd` depend on elapsed
time. The compiler rejects those methods by name.

### Keyed collections

Map and Set use native, open-addressed hash indexes with a separate insertion
order list. Integer and string tables keep keys in specialized representations
until mixed keys require boxed storage. Iterators share the compiler's ordinary
iterator protocol and keep a live position across deletes, clears and appends.
The standard iteration path keeps its position in the native iterator record
while the iterator's next method is pristine. A custom return hook can observe
a materialized iterator at the same position. Constructors and Set operations
use the current adder or set-like methods and propagate iterator completions. See [ECMA-262 keyed collections](https://tc39.es/ecma262/multipage/keyed-collections.html)
and [V8's OrderedHashTable](https://chromium.googlesource.com/v8/v8/+/ae8f83fe08f877d769ce8da8271ee49c6bc92e68/src/objects/ordered-hash-table.h)
for the insertion-order and SameValueZero precedent.

WeakMap, WeakSet, WeakRef and FinalizationRegistry use weak heap edges.
WeakMap values follow key reachability, and WeakRef keeps returned targets
alive through the host checkpoint. The existing dispatcher admits registry
cleanup after collection. Explicit unregister removes every registration for
the matching token. [Native heap design](gc.md)

## Process entry metadata

The native executable supplies the original operating system arguments.
`process.argv[0]` and `process.execPath` identify the native executable,
`process.argv[1]` identifies the absolute source entry selected at build time,
and the remaining entries carry the caller's arguments. `process.argv0`
preserves the original executable argument supplied by the caller.

## C ABI interop through `node:ffi`

Named imports of `getRawPointer`, the numeric `get*` and `set*` helpers, and
`suffix` are available now. The memory helpers borrow the backing store of an
ArrayBuffer or view, including its byte offset, and read and write unaligned
values in native byte order. Addresses and 64-bit integer results are BigInts.
The caller controls the lifetime of any address it keeps.

`toString` reads a NUL-terminated UTF-8 string, returning `null` for address
zero. `toArrayBuffer` copies foreign bytes by default. Pass `false` to create
a writable ArrayBuffer over the original bytes. Typed arrays over that buffer
share the same storage, which the caller must keep alive.

Direct ESM calls to the named `dlopen` export support literal definitions with
explicit `arguments` and `return` fields **(now)**. Spell types as strings or
read them directly from the named, frozen `types` export. The library path can be a
runtime string or `null`. The compiler emits one typed C ABI wrapper per
signature. Library loading and symbol resolution happen when JavaScript calls
`dlopen`. Wrappers remain ordinary callable values and become invalid when
their library closes. The supported signatures cover `char`, signed and
unsigned 8-, 16-, 32- and 64-bit integers, floats, doubles, void and pointers.
Pointer arguments borrow ArrayBuffer and
view storage or use a temporary NUL-terminated UTF-8 copy of a string.

Invalid literal signatures throw at the `dlopen` call. A library-open failure
precedes signature validation. If signature or symbol resolution fails after
opening, `dlopen` calls the library's current `close` method.

The source uses Node's experimental `node:ffi` API. For a library supplied at
build time, pass `--ffi-link <literal-path>` together with the native linker
inputs. For example, this source can resolve `point_translate` through the
dynamic loader, a linked shared library, or a linked archive.

```ts
import { dlopen } from 'node:ffi';
const { functions } = dlopen('./libinterop.so', {
  point_translate: { arguments: ['pointer', 'int32', 'int32'], return: 'int32' },
});
const point = new Int32Array([11, 20]);
functions.point_translate(point, 3, 8);
```

```sh
tsllvm build example.mjs --ffi-link ./libinterop.so -L . -l static=interop
tsllvm build example.mjs --ffi-link ./libinterop.so -L . -l dylib=interop -Xlinker -rpath -Xlinker '$ORIGIN'
```

| Case | What tsllvm emits |
|---|---|
| Literal path selected by `--ffi-link` with `-l static=…` | a direct C ABI call resolved against the archive |
| Literal path selected by `--ffi-link` with `-l dylib=…` | a direct C ABI call resolved by the platform's dynamic linker |
| Other paths including runtime strings and `null` | `dlopen` and `dlsym` when JavaScript resolves the library and symbols, then typed calls through the returned pointers |
| Signatures computed at runtime | a compile-time unsupported-signature diagnostic for direct calls |
| `function` arguments (callbacks) | a generated C-ABI trampoline that enters the compiled JS closure |
| Memory helpers (`getInt32`, `setFloat64`, `toArrayBuffer`, …) | native reads, writes, copies and borrowed views |

Linked library objects expose addresses for the symbols in the literal
definitions. Each symbol must resolve unambiguously in the native link.
Closing the JS handle invalidates its wrappers. Linked libraries stay loaded
for the life of the executable. Structs can be passed by pointer using
caller-provided storage with the foreign library's layout and alignment.

`lib.registerCallback` creates a native callback pointer from a JS closure
and an optional Node signature. Callbacks enter the ordinary compiled JS ABI
on the registering thread. `lib.unregisterCallback` and `lib.close` release
the associated trampolines. The callback backend uses libffi closures on
hosts built with the libffi headers and loads libffi when registering the
first callback. Outbound calls use their compiled signatures. Weak callback
references are pending the shared weak-reference runtime.

### C exports

In a library build, the entry ES module can expose local synchronous function
declarations as C symbols. Each parameter must have an explicit TypeScript
`number` annotation and the result must be annotated `number` or `void`.
For example, `export function twice(x: number): number { return 2 * x; }`
generates `double tsllvm_c_twice(double);`. JS numbers use the native C
`double` ABI. The wrapper checks a numeric result before unboxing. Uncaught
exceptions and return-type failures use the program's fatal exception boundary.

The first call evaluates the module graph. Later calls read the current export
binding and preserve module state. Call from one host thread without concurrent
or reentrant entry. Choose `--kind=staticlib` for an archive or `--kind=dylib`
for an ELF shared library or Mach-O dylib. Select the native archiver with `--archiver`, which overrides
`TSLLVM_AR` and the default `ar`. Static consumers link the archive and the
system math library. The driver writes a sibling `.h` file with every library.
Use `--emit=h -o -` to inspect the header alone.

Anonymous default exports, nonfunction exports, re-exports, async and generator signatures,
generic functions, and native pointer or narrow integer signatures require
additional ABI support. C libraries require synchronous module graphs and
code that can run without the Node dispatcher. Linux libraries can link the
native RegExp archive. Static archives require code that can run without the
separately linked ICU provider.

## Building tsllvm itself

- Cargo builds the Rust driver with ThinLTO in the release profile.
- The C++ backend statically links LLVM/MLIR 23 in release builds. Development builds use shared LLVM/MLIR libraries.
- The runtime ships inside the binary as bitcode **(now)**.
- Which language goes where is decided by what each part needs from LLVM (`docs/building.md`, "Which language for what").

## First-class functions and closures (now)

Ordinary function expressions, arrows and supported function declarations can
be passed, returned and called as values. Calls to known, unreassigned
declarations are direct. Missing arguments are `undefined` and excess
arguments are evaluated before the call.

Each function object has a native entry point, an environment, and name and
arity metadata. Captures copy values when the binding cannot change or be
observed before initialization. Shared bindings that can change use cells.
A classic `for (let …)` creates new bindings before the first test and
before each update. Reads through a captured lexical binding enforce the
temporal dead zone.

The function object exposes `.name`, `.length` and, for ordinary functions,
`.prototype`. Constructors receive a fresh object as `this` and can return a
replacement object. Method calls pass the receiver, strict detached calls
pass `undefined`, and arrows capture their enclosing receiver. Sloppy calls
that would bind an observed `this` to `globalThis` are rejected when identified
by the compiler.

## Synchronous iteration and generators (now)

`for-of`, array destructuring and spread acquire an iterator through
`Symbol.iterator`. Calls and constructors can spread arguments, and rest
parameters bind a fresh array of the remaining arguments. Array and string
iterators expose native `next` methods. A packed array with pristine iterator
methods can use an indexed path.

Generator calls initialize parameters before handing control back to the caller.
The first `next` enters the body through a native resume function. `yield`,
`yield*`, `return`, and `throw` share the ordinary completion paths, including
`finally`. A guarded counted generator consumed by a private numeric reduction
can lower to a single loop. Compare its cost with the materialized generator
using `mise run bench -- --filter 'generator-*.js'`. Async functions, async
generators and `for await` share native frame splitting and Promise reaction
dispatch. Top-level await also uses native suspension, with evaluation
ordering owned by the module graph.
See the [execution substrate](design/execution-substrate.md).

## Ordinary objects (now)

Object literals support shorthand, computed string and symbol keys, methods,
accessors, spread, and the literal `__proto__` initializer. Property reads,
writes, deletion, `in`, `instanceof`, and `for-in` support ordinary prototype
chains. `for-in` visits array-index keys numerically, then other strings in
insertion order at each prototype. String, Number and Boolean have native
wrapper objects and `valueOf` methods. The Object and Function
intrinsic libraries are still partial.

Objects share hidden classes with per-field representations. Writes widen
fields through shape transitions. Each read site has a data-only cache for own
properties, and deletion or growth past the shape limit switches the instance
to hash-indexed dictionary storage. A single non-escaping read of an own
data property on a fresh literal is folded to its initializer by the
canonicalizer. The initializers still execute in source order. Objects,
slots, closures and cells share the non-moving runtime heap. Supported
Linux and Apple Silicon macOS executables collect at host boundaries and
eligible loops in the generated entry. [Native heap](gc.md)

Console inspection covers ordinary objects, including nested values, accessor
labels, cycles, and null prototypes. Pending coverage includes Error stacks,
numeric and JSON substitutions for objects, custom object coercions in
format substitutions, and hidden properties on custom prototype chains.

## Switch statements (now)

Switches with at least four distinct signed 32-bit numeric literal cases
can use native integer dispatch. Exact Number matching, duplicate labels,
default placement and case-body fallthrough follow JavaScript semantics.

## Exceptions (now)

Native code supports `throw`, `catch`, and `finally` with direct and indirect
calls. A finalizer that completes normally resumes the saved completion.
A finalizer can also replace that completion with a throw, return, break,
or continue. Fatal exceptions write a diagnostic to stderr and exit with
status 1.

Caught built-in errors are ordinary Error instances with class-specific
prototypes, `.name` and `.message`. The Error, TypeError, RangeError,
ReferenceError and SyntaxError constructors are available as values. Catch
bindings support destructuring. Fatal primitive and ordinary object
throws have Node-style source excerpts at supported CommonJS and host
callback boundaries. ESM startup and queued microtasks use the pinned
Node loader and anonymous callback locations, respectively. Fatal object
inspection uses the shared inspector with a depth of five.

The Error constructor exposes replaceable `stackTraceLimit`,
`prepareStackTrace` and `captureStackTrace` properties. Explicit capture
installs a lazy stack on the target. Error construction in a logical call
scope captures synchronous source call sites for lazy formatting.
`Error.prototype.stack` follows the Error stack accessor proposal, so Error
instances have no own `stack` property, unlike Node; the string keeps Node's
format.
Console arguments that can contain built-in errors still get a compiler
diagnostic. Fatal Errors with an own stack use Node-style source excerpts
and stack text at supported host boundaries.
[Stack and fatal diagnostics coverage](https://github.com/Rajaniraiyn/tsllvm/issues/513)
