# Contributing

`tsllvm` is still changing at the architecture level. Before writing code,
read [`ARCHITECTURE.md`](ARCHITECTURE.md) and check that the change fits the
resolved HIR to semantic IR migration.

## Ground rules

- Preserve ECMAScript observable behavior. TypeScript annotations may inform
  optimization, but they do not change runtime semantics.
- Reject unsupported syntax explicitly. Never omit or approximate a source
  construct without a documented semantic reason.
- Keep OXC nodes out of the replacement backend. Cross-references in HIR use
  stable typed IDs.
- Add a generic path or a proof whenever an optimization specializes behavior.
- Keep patches narrow. Performance work should include repeatable measurements;
  semantic work should include a focused regression test.

## Checks

Run these before opening a pull request:

```sh
cargo test --workspace
cargo clippy -p ts-hir -p ts-resolver -p ts-analysis --all-targets -- -D warnings
git diff --check
```

The root backend has existing warning and formatting debt. Do not use unrelated
cleanup to hide the behavior change under review.

For performance changes, follow [`benchmarks/README.md`](benchmarks/README.md)
and include the workload, machine, toolchain, and repeated before/after values.
