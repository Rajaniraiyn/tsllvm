# tsllvm

A spec-faithful JavaScript/TypeScript to native compiler built on MLIR and LLVM. It has no interpreter fallback, can run AOT-only or AOT plus an IR-level JIT, and keeps tracing GC to a minimum.

This is v2, a restart. Everything before the `v2` commit is an abandoned earlier prototype and is kept only as history.

```sh
mise install && mise run build            # fetches the pinned toolchain on first build
target/ci/tsllvm run hello.js             # or: target/ci/tsllvm build hello.js -o hello
```

- Principles: [`docs/principles.md`](docs/principles.md)
- Design: [`research/00-synthesis.md`](research/00-synthesis.md). Source-verified research is in [`research/verified/`](research/verified/).
- Track work in [GitHub milestones](https://github.com/Rajaniraiyn/tsllvm/milestones). The [roadmap design](research/design/roadmap.md) and [research survey](research/05-survey.md) explain the decisions and evidence.
- Platforms and targets: [`research/design/platform.md`](research/design/platform.md)
- Building, testing, CI: [`docs/building.md`](docs/building.md)
- The end-state CLI, linking and `node:ffi` C-ABI interop: [`docs/product.md`](docs/product.md)
