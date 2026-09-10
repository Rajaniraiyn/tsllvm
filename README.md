# tsllvm — strict TypeScript subset → native code (OXC + LLVM)

Pure-Rust AOT compiler: OXC parses TS, Inkwell lowers to LLVM IR,
system linker produces a standalone binary. No JS engine, no JIT.

```sh
cargo run -q -- run examples/basic.ts
cargo run -q -- build examples/basic.ts -o /tmp/basic --emit-llvm -O3 --explain-types
```

## Current scope (V0 numeric core, GC-free)

- `let/const/var` with optional `: number` / `: boolean` (+ inference notes)
- `function`, `return`, arithmetic, comparisons, `&&/||/??`, ternary, `++/--`
- `if/else`, `while`, `for`, blocks, `break`/`continue`
- `console.log/warn/error/info/debug(...)` + bare `print(...)` → native `printf`
- Top-level statements run in `main() -> i32`

## Design (vs perry-ts / scriptc / ts-aot)

- **OXC frontend** (arena-allocated, like Perry's SWC choice but faster).
- **Typed fast paths**: declared/inferred types select native representations
  (`double` now, `i32` later); unknowns stay generic `f64` today, NaN-boxed
  `i64` word later — same end state as Perry/JavaScriptCore NaN-boxing.
- **Inline, not opaque**: arithmetic, bumps, and `console.*` lower to inline
  LLVM IR so LLVM's middle-end (GVN, LICM, vectorization, inlining) sees
  through them. Perry's Cranelift→LLVM lesson: opaque runtime calls cost 70x.
- **Pruning before IR**: type-level decls erased, unreachable functions
  eliminated (reachability from top-level roots), pure numeric binops
  constant-folded.
- **GC optional** (`--features gc`, off by default): numeric core allocates
  nothing. Heap values later: bump-alloc inline IR + ladder
  arena → conservative → precise shadow-stack (`llvm.gcroot`) → statepoints
  only if profiling demands. Zero-cost when unused.
- **Modern LLVM only**: opaque pointers, `llvm.pow.f64` intrinsic,
  opt-level on the `TargetMachine`, IR verification, live-module object
  emission (no IR-text round-trip).

## Layout

- `src/frontend.rs` — OXC parsing, diagnostics
- `src/types.rs` — optional-type lattice + inference hints (pure, tested)
- `src/codegen/mod.rs` — driver, `Gen` pipeline, functions, `main`
- `src/codegen/stmt.rs` — statements + loops
- `src/codegen/expr.rs` — expressions + call dispatch
- `src/codegen/fold.rs` — pruning + const-eval (LLVM-free)
- `src/globals/mod.rs` — `Global` trait + registry (add a global = new file + 1 line)
- `src/globals/console.rs` — `console.*` + `print` → inline `printf`
- `src/optimizer.rs` — TargetMachine, object emission, linking
- `src/gc.rs` — optional-GC root API (no-op without `gc` feature)
- `tests/e2e_basic.rs` — compile→link→run + IR-guarantee assertions

See `ARCHITECTURE.md` for the cross-language performance map
(Rust/Zig/Go/Java/Swift/Kotlin concepts).
