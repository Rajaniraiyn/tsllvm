# ARCHITECTURE — maximal performance, JS/TS compatible

Pipeline: OXC parse → type tagging/inference → reachability pruning →
const-fold → Inkwell LLVM IR → TargetMachine object → `cc` link.

## Borrowed concepts (why each earns its place)

| Lang | Concept | Our application | Status |
|------|---------|-----------------|--------|
| Rust | Ownership → escape analysis | Non-escaping locals are entry-block `alloca`s; `mem2reg` promotes to registers. Test: no `malloc/free/gcroot` in numeric IR | done (`alloca_entry`, `numeric_core_allocates_nothing_on_heap`) |
| Rust | Monomorphization | Generic instantiations compile per concrete type (zero-cost generics) | planned (needs HIR) |
| Zig | `comptime` const-eval | `fold_const`: nested/unary/logical const exprs fold pre-LLVM | done |
| Zig | Explicit allocators, no hidden allocs | Bump/arena seam; numeric core allocates nothing | arena planned for strings |
| Go | Static binary, fast cold start | No engine, `main() -> i32`, feature-linked runtime | done |
| Go | Optional precise GC | Shadow-stack roots → mark-sweep behind `gc` feature; zero-cost when off | API stub (`gc.rs`) |
| Java | Tiered/PGO | `-O0..-O3` now; InstrProf PGO (`--pgo-generate/use`) later | roadmap |
| Swift | ARC + COW value semantics | Numbers are values (never refcounted); future arrays/strings: ARC + copy-on-write, deterministic, no safepoints | planned |
| Kotlin | Value/inline classes | Representation selection: proved `i32` values avoid `f64` round-trips; helpers get `inlinehint` | `NumericHint` recorded; specialization planned |
| Perry | Inline hot ops, never opaque calls | Arithmetic, `console.*`, bump-alloc lower to inline IR | done |
| Perry | NaN-boxed 64-bit dynamic value | Doubles inline; objects/strings/bools in NaN payloads | planned (post-`f64` core) |
| scriptc | 3-tier honesty | Native fast path / dynamic fallback / clear "unsupported" error (never silent miscompile) | done (tier 1; tiers 2–3 planned) |
| Deno/Bun | `import.meta.main` entry guard | Per-module constant folded at compile time; no invented main API | done |
| ES2026 | static module syntax | AOT mini-bundler: named/default/side-effect imports, topo evaluation, collision + cycle errors; namespace/dynamic/deferred need loader | done (static subset) |
| ES2026 | explicit resource management | `using` via scope-depth disposal (LIFO `dispose()` direct calls); `await using` needs async | done |
| Zig | no hidden allocations, safety checks | Escape analysis → stack promotion (autofree, proven malloc-free IR); bounds/null/trap checks; `ts_alloc` seam | done |
| Rust | poll-based futures without a runtime | Phase-1 async: eager bodies, resolved-promise values, microtask queue + drain, ordering-correct `.then`; true suspension with pending IO later | done (phase 1) |
| Go/Node | single-threaded reactor | Cooperative timers (deadline-ordered `nanosleep` drain); unhandled rejections trap loudly | done |

## Non-goals for V0

Heap, strings-as-values, closures, classes, exceptions. Each has a
landing slot above; none changes the OXC frontend or `Global` trait.

## Module map

- `frontend` — parsing + diagnostics
- `types` — optional-type lattice (pure)
- `codegen/{mod,stmt,expr,fold}` — lowering pipeline (`Gen` is `pub(crate)`
  so lowering stays in one pipeline while living in four files)
- `codegen/fold` — pruning + const-eval (LLVM-free)
- `globals/*` — pluggable host bindings via `Global` trait + `REGISTRY`
- `optimizer` — TargetMachine, object emission, linking
- `gc` — optional collector hooks (no-op without `gc` feature)
