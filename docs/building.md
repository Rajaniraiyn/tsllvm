# Building

Toolchains are pinned in `mise.toml` and installed per project. Nothing is installed globally.

```sh
mise install          # cmake, ninja, ccache, python, uv, node, rust, lit, actionlint
mise run build        # configure + build
mise run test         # lit tests
```

mise doesn't package LLVM/MLIR, so install LLVM 23+ with MLIR development files separately:

- Debian/Ubuntu: `apt.llvm.org` packages `llvm-23-dev llvm-23-tools libmlir-23-dev mlir-23-tools clang-23 lld-23` (this is what CI uses, see `.github/actions/setup-llvm`).
- Elsewhere: point `MLIR_DIR` at an LLVM 23+ install's `lib/cmake/mlir`.

## CI

Day-to-day building and testing happen in GitHub Actions on pull requests. `.github/workflows/ci.yml`:

- A `changes` job filters by path, and only the affected component jobs run.
- `ci-ok` is the only required status check, and it passes when every job it depends on succeeded or was skipped.
- Pushing to a PR cancels its in-flight runs. ccache and the LLVM `.deb` files are cached. Only `main` writes the ccache, and PRs restore from it.
- Every third-party action is pinned to a commit SHA.
- Target: under 5 minutes per PR job, under 1 minute when it's a cache hit or the job is skipped.
