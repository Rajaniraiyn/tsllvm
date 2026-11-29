# tsllvm

A spec-faithful JavaScript/TypeScript to native compiler built on MLIR and LLVM. It has no interpreter fallback, can run AOT-only or AOT plus an IR-level JIT, and keeps tracing GC to a minimum.

This is v2, a restart. Everything before the `v2` commit is an abandoned earlier prototype and is kept only as history.

The design lives in [`research/00-synthesis.md`](research/00-synthesis.md).
