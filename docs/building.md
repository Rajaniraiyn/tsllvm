# Building

There's one build system (Cargo) and one external dependency (LLVM/MLIR 23).

| Piece | Language | Built by |
|---|---|---|
| Front end, driver, test runners (`crates/tsllvm`, `crates/xtask`) | Rust | Cargo |
| MLIR dialect, lowering, LLVM codegen (`crates/tsllvm-backend/cpp`) | C++ | `crates/tsllvm-backend/build.rs` (mlir-tblgen + `cc`), links `libMLIR.so`/`libLLVM.so` |
| Runtime (`runtime/`) | C | the same build script compiles it to LLVM bitcode with clang and embeds it in the binary |

Compiling a JS program runs entirely in-process: parse → `dyn` MLIR → lowering → LLVM IR → link with the runtime bitcode → internalize → `-O2` → object. The only external tool is the system C compiler driver (`cc`, or `TSLLVM_CC`), used as the linker.

## Setup

```sh
# LLVM/MLIR 23 (Debian/Ubuntu; CI does exactly this, see .github/actions/setup-llvm)
sudo apt install llvm-23-dev llvm-23-tools libmlir-23-dev mlir-23-tools clang-23 clang-format-23
mise install            # Rust 1.100.1, Node 26 (the oracle), actionlint
```

On other systems, set `LLVM_CONFIG` to an LLVM 23+ `llvm-config` built with MLIR (`libMLIR.so`).

## Tasks

| | |
|---|---|
| `mise run build` | build the compiler (`target/ci/tsllvm`) |
| `mise run test` | unit tests, the MLIR FileCheck suite, codegen tests |
| `mise run test262` | test262 parse-phase conformance (front end only; doesn't need LLVM) |
| `mise run difftest` | compile `tests/e2e` and compare against Node at -O2 and -O0 |
| `mise run lint` / `mise run fmt` | rustfmt, clang-format-23, clippy |

`cargo build -p tsllvm --no-default-features` builds the front end without the backend, so it doesn't need LLVM.

## CI

`.github/workflows/ci.yml` runs three jobs in parallel. `ci-ok` is the single required check.

- `frontend`: no LLVM. Runs fmt, clippy, unit tests and test262.
- `compiler`: installs LLVM 23 from apt.llvm.org (the .debs are cached). Runs clang-format, clippy, the FileCheck suite and the difftests against Node.
- `workflows`: runs actionlint when `.github/` changes.

Only `main` writes the build caches, and every third-party action is pinned to a commit SHA. Changes that touch only docs or research skip everything except `ci-ok`.

## Toolchain policy

The toolchain is frozen at Rust 1.100.1, LLVM/MLIR 23 and Node 26. Upgrades are deliberate PRs that change one pin at a time.
