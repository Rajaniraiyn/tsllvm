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

## Cross-compilation

`tsllvm build x.js -o x --target <zig-triple>` builds for another OS or architecture, for example `aarch64-linux-musl`, `riscv64-linux-musl`, `x86_64-macos`, `aarch64-macos` or `x86_64-windows-gnu`.

LLVM 23 does all the code generation. The program and the runtime are merged into one module, internalized and optimized together, then emitted as a single object. Zig (pinned in `mise.toml`) is used for just two things: it provides the target's libc headers through its preprocessor, and it links the final executable against the target's libc. CI compiles every e2e program for musl x86-64, aarch64 and riscv64, runs them under qemu, and checks the output against Node. It also cross-links for macOS and Windows.

### Why the MLIR plugin still builds with CMake

The `tsllvm-opt` C++ code links against prebuilt LLVM/MLIR 23 libraries, which are built against libstdc++. `zig c++` always uses its bundled libc++, and the two C++ ABIs can't be mixed in one binary. Building the MLIR code with Zig would mean building all of LLVM/MLIR from source with Zig, which takes hours per cold CI run. MLIR's TableGen integration also ships as CMake modules (`AddMLIR`). The C++ surface is deliberately tiny (dialect definitions and passes), so CMake stays at that one boundary, and everything else (the Rust driver, runtime and cross toolchain) avoids it.
