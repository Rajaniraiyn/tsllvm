# tsllvm: TypeScript and ECMAScript to native code

The project targets ECMAScript 2026 and Node.js observable compatibility with
native AOT output and LLVM optimization. Internals are unconstrained: runtime
components and external libraries are used only when their compatibility or
measured performance justifies their binary-size, CPU, and RAM cost.

The current implementation is a legacy prototype with a restricted value
model. It demonstrates direct native lowering and several useful fast paths,
but it is not yet a conforming ECMAScript implementation. New development is
moving through resolved HIR and semantic IR before LLVM. See
[`ARCHITECTURE.md`](ARCHITECTURE.md) for the target design and migration plan.

```sh
cargo run -q -- run examples/basic.ts
cargo run -q -- build examples/basic.ts -o /tmp/basic --emit-llvm -O3 --explain-types
cargo run -q -- run examples/imports_main.ts   # static imports (bundled)
```

## Modules (static, AOT-bundled — spec behavior, no loader)

```ts
// lib.ts
export function add(a: number, b: number): number { return a + b; }
if (import.meta.main) { console.log("entry only"); } // false on import
// main.ts
import { add } from "./lib.ts";
if (import.meta.main) { console.log(add(40, 2)); }   // true in entry
```

Supported: `import {a}`, `import {a as b}`, `import "./side"`,
`import d from` (+ matching `export`/`export default` forms),
`import.meta.main/.url/.filename/.dirname`. Rejected loudly (never
silently): `import * as ns` (needs module records), `import()` and
deferred imports (need the async loader), `export *` re-exports,
cycles, cross-module name collisions.

## Current scope (V0: strict subset, GC-free)

- `let/const/var` with optional `: number` / `: boolean` (+ inference notes)
- `function`, `return`, arithmetic, comparisons, `&&/||/??`, ternary, `++/--`
- `if/else`, `while`, C-style `for`, `for-of` (arrays/Sets/Maps/generators),
  blocks, `break`/`continue`
- `number[]` (bounds-checked, integer-exact), spread, `push/pop/slice/concat/indexOf/includes/reverse/sort`,
  `a.length=` truncate/extend, `new Array()`/`Array()`/`Array.isArray`,
  objects (sealed shapes, nested, spread, `in`, `Object.assign`),
  classes (fields/ctor/methods/`new`/`this`, cycles via
  self-annotations), `Set`/`Map` (SameValueZero, order-preserving),
  generators (top-level-yield state machines, `next()`/`for-of`),
  const numeric enums (inlined)
- `using x = new C()` (scope-depth disposal, LIFO, `dispose()` protocol)
- `async function` / `await` (incl. top-level await), `Promise.resolve`/
  `reject`/`then`/`catch`/`finally`, `queueMicrotask`, `setTimeout`/
  `clearTimeout` (cooperative single-threaded reactor, spec ordering)
- `switch` (fallthrough, `break`/`continue`-through), `do-while`,
  `for-in` (array indices), `?.` chains, `void`, comma sequences,
  `as`/`satisfies`/`!` erasure, `||=`/`&&=`/`??=`, `in`, `isNaN/isFinite`,
  `typeof`/templates in console
- `console.log/warn/error/info/debug/assert(...)` + `print(...)`,
  `Math.*` (intrinsics) + constants, `Number.*` predicates + constants,
  `process.exit()`, `new Object()`
- Static imports (bundled) + `import.meta.main/.url/.filename/.dirname`;
  `import()` reserved as the future async-loader keyword form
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
- `src/bundler.rs` — static-import resolution + topo order (no loader)
- `src/codegen/imports.rs` — exports map, import aliasing, default slots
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
