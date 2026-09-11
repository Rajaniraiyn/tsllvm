# tsllvm

`tsllvm` is an experimental TypeScript and JavaScript ahead-of-time compiler.
It parses source with OXC, emits LLVM IR, and links native executables.

The long-term goal is ECMAScript 2026 and Node.js observable compatibility
without requiring the compiler to copy the internal design of an existing
JavaScript engine. That goal is not complete. The current executable backend
supports a useful subset of the language, but it is not a drop-in replacement
for Node.js and should not be used to compile untrusted programs.

## Try it

The build currently expects:

- Rust 1.96 or newer
- LLVM 22, including `llvm-config`, `llvm-nm`, and the development libraries
- a system C compiler available as `cc`

LLVM 22 must be visible to `llvm-sys`. On systems with several LLVM releases,
set `LLVM_SYS_221_PREFIX` to the LLVM 22 installation prefix.

```sh
git clone https://github.com/Rajaniraiyn/tsllvm.git
cd tsllvm
cargo build --release

cargo run --release -- run examples/basic.ts
cargo run --release -- build examples/basic.ts -o /tmp/basic -O3
cargo run --release -- check examples/basic.ts > /tmp/basic.ll
```

`build` accepts `--emit-llvm` and `--explain-types`. Run `cargo run -- --help`
for the full command reference.

## Architecture

There are two compiler paths in this repository:

- The root crate contains the working prototype backend. It lowers OXC syntax
  directly to LLVM and powers the command-line interface.
- `crates/hir`, `crates/resolver`, and `crates/analysis` form the replacement
  pipeline. They own syntax-independent program data, resolved bindings and
  scopes, closure captures, and conservative call-target facts.

New compiler work belongs in the replacement pipeline. The direct backend is
kept for regression tests and performance experiments, not as the semantic
foundation of the finished compiler. [`ARCHITECTURE.md`](ARCHITECTURE.md)
defines that boundary and the migration plan.

## Current state

The prototype backend covers numeric code, functions and closures, control
flow, strings, arrays, plain objects, selected classes and collections, static
imports, exceptions, generators, and an early async/promise runtime. These
features have focused tests, but their behavior is not yet complete ECMAScript.

Important missing work includes generic JavaScript values, prototype and
property-descriptor semantics, UTF-16 strings, complete module linking, memory
management, suspension semantics, and Node host APIs. Unsupported syntax is
intended to fail explicitly rather than compile incorrectly.

## Development

```sh
cargo test --workspace
cargo clippy -p ts-hir -p ts-resolver -p ts-analysis --all-targets -- -D warnings
bash scripts/measure-baseline.sh
```

The legacy backend still emits warnings and contains known unsafe code. New HIR,
resolver, and analysis code is held to strict Clippy checks while that backend
is replaced in measured slices.

Benchmark results are machine-specific. See
[`benchmarks/README.md`](benchmarks/README.md) before comparing numbers.

## Contributing

Read [`CONTRIBUTING.md`](CONTRIBUTING.md) before opening a pull request. Small,
tested changes that preserve observable JavaScript behavior are preferred over
large rewrites.

## License

MIT. See [`LICENSE`](LICENSE).
