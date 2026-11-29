# Building

There's one build system (Cargo) and one external dependency (LLVM/MLIR 23).

| Piece | Language | Built by |
|---|---|---|
| Front end, driver (`crates/tsllvm`) | Rust | Cargo |
| MLIR dialect, lowering, LLVM codegen (`crates/tsllvm-backend/cpp`) | C++ | `crates/tsllvm-backend/build.rs` (mlir-tblgen + `cc`), links `libMLIR.so`/`libLLVM.so` |
| Runtime (`runtime/`) | C | the same build script compiles it to LLVM bitcode with clang and embeds it in the binary |
| Dev scripts (`scripts/`: test262, difftest, FileCheck runner) | TypeScript | nothing. Bun runs them directly, so there's no compile step and editing a runner is instant |

Compiling a JS program runs entirely in-process: parse → `dyn` MLIR → lowering → LLVM IR → link with the runtime bitcode → internalize → `-O2` → object. The only external tool is the system C compiler driver (`cc`, or `TSLLVM_CC`), used as the linker.

## Setup

```sh
# LLVM/MLIR 23 (Debian/Ubuntu; CI does exactly this, see .github/actions/setup-llvm)
sudo apt install llvm-23-dev llvm-23-tools libmlir-23-dev mlir-23-tools clang-23 clang-format-23
mise install            # Rust, Node (oracle), Bun (scripts), oxlint, actionlint; checksums pinned in mise.lock
```

On other systems, set `LLVM_CONFIG` to an LLVM 23+ `llvm-config` built with MLIR (`libMLIR.so`).

## Tasks

CI runs the same `mise` tasks, so `mise run ci` locally means a green CI run.

| | |
|---|---|
| `mise run ci` | everything CI runs |
| `mise run build` | build the compiler (`target/ci/tsllvm`) |
| `mise run test` | unit tests, the MLIR FileCheck suite, codegen tests |
| `mise run test262` | test262 parse-phase conformance (front end only; doesn't need LLVM) |
| `mise run difftest` | compile `tests/e2e` and compare against Node at -O2 and -O0 |
| `mise run lint` / `mise run fmt` | rustfmt, clang-format-23, clippy |

`cargo build -p tsllvm --no-default-features` builds the front end without the backend, so it doesn't need LLVM.

## CI

`.github/workflows/ci.yml` runs three jobs in parallel. `ci-ok` is the single required check.

- `frontend`: no LLVM. Runs rustfmt, clippy, oxlint, unit tests, `bun test` and test262. The test262 run feeds the front-end-only `tsllvm parse --batch` binary across all cores and takes about 1 second.
- `compiler`: installs LLVM 23 from apt.llvm.org (the .debs are cached). Runs clang-format, clippy, the FileCheck suite and the difftests against Node.
- `workflows`: runs actionlint when `.github/` changes.

Only `main` writes the build caches, and every third-party action is pinned to a commit SHA. Changes that touch only docs or research skip everything except `ci-ok`.

## Why Node and not Bun as the oracle

The difftests compare against **Node.js**, because Node is the behavior tsllvm promises to match. On our own fixtures, Bun 1.4.5 departs from both ECMA-262 and Node:

- It rejects `function f(a, a) {}` in sloppy mode at parse time. The spec allows it.
- It reports `const c = 1; c = 2;` as an early error. Per the spec and in Node it's a runtime TypeError, so `console.log` output before that line never appears.
- Its `util.format` differs for `%i`, `%f`, `%o` and `%d` with `-0`.

Bun would make a good second target to diff against later, as a compatibility report. It can't be the source of truth.

## Toolchain policy

The toolchain is frozen at Rust 1.100.1, LLVM/MLIR 23 and Node 26. Upgrades are deliberate PRs that change one pin at a time.
