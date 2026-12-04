# Building

Cargo builds the compiler against LLVM/MLIR 23 managed by mise.
The runtime also uses pinned third-party sources.

| Piece | Language | Built by |
|---|---|---|
| Front end (`crates/tsllvm-frontend`), driver and CLI (`crates/tsllvm`) | Rust | Cargo |
| MLIR dialect, lowering, LLVM codegen (`crates/tsllvm-backend/cpp`) | C++ | `crates/tsllvm-backend/build.rs` (mlir-tblgen + `cc`), links the LLVM and MLIR libraries |
| Runtime (`runtime/`) | C | the same build script compiles the runtime translation units with Clang, links them with `llvm-link`, and embeds a bitcode variant for each value encoding |
| Dev scripts (`scripts/`: test262, difftest, FileCheck runner) | TypeScript | nothing. Node 26 runs them directly via type stripping, so there's no compile step and editing a runner is instant |

Host code generation runs in-process: parse → `dyn` MLIR → lowering → LLVM IR → link with the embedded runtime bitcode → internalize → optimize → object. Executables link through a C compiler driver (`cc`, `TSLLVM_CC`, or `--linker`). For foreign targets, Clang 23 preprocesses the bundled translation units with target headers. On a cache miss, the driver compiles each unit to bitcode and links them in-process before caching the combined runtime. See [product.md](product.md) for driver flags and sysroot setup.

Ordinary host Linux `-O0` executable builds link a precompiled runtime object
for the selected value encoding. Other builds, including optimized variants
and builds that emit intermediate IR, use the runtime bitcode by default.
Test262 execution, difftest, and fuzz select `--runtime-link=precompiled`
on Linux with the default linker. At `-O2`, LLVM imports small runtime
definitions for inlining if the native object can resolve their references.
Set `TSLLVM_TEST_FULL_LTO=1` to run the same tests with whole-runtime bitcode
linking at either optimization level.

On x86-64 and AArch64 Linux, dynamic RegExp uses the same pattern frontend as
AOT plus a small C native backend. The executable linker uses
`libtsllvm_regexp.a` from beside the compiler. The archive is a build
input. The produced executable can run independently of the compiler, LLVM
and MLIR, including with `--static`. The compiler excludes the archive's
parser and emitter when its reachability analysis can rule out runtime
pattern compilation.

`mise run build` and `mise run test:native` stage the host archive automatically.
For a foreign target, build the archive using the matching Rust target and
set `TSLLVM_REGEXP_ARCHIVE` to its absolute path when building the JS
executable. Use the same architecture and libc for the archive, Clang
sysroot and system linker. For AArch64 glibc with cross tools installed:

```sh
mise run build:regexp:aarch64
TSLLVM_REGEXP_ARCHIVE="$PWD/target/aarch64-unknown-linux-gnu/ci/libtsllvm_regexp.a" \
  tsllvm build pattern.js --target=aarch64-linux-gnu --sysroot=/usr/aarch64-linux-gnu \
  --linker=aarch64-linux-gnu-gcc --link-arg=--sysroot=/ --static -o pattern
```

The Ubuntu cross glibc linker scripts use absolute paths under
`/usr/aarch64-linux-gnu`. The linker-only sysroot flag lets the installed
cross linker resolve those paths while Clang still uses the target headers.

For x86-64 musl, run `mise run build:regexp:musl` and use a musl C toolchain and sysroot. The task
bundles Rust's target-provided libunwind. The system linker supplies the musl
C runtime.
For `--kind=obj`, supply the archive when linking an object that references
runtime RegExp compilation. Other platforms retain AOT matcher support.

## Setup

```sh
mise install
mise run build                              # target/ci/tsllvm
target/ci/tsllvm run hello.js               # compile and run
target/ci/tsllvm build hello.ts -o hello    # or build an executable
```

`mise install` fetches Rust and Node. LLVM/MLIR 23 and Clang 23 (about 1.6 GB
from conda-forge, Linux x86-64/AArch64 and macOS) install on the first native
task such as `mise run build`; ClangFormat, oxlint and actionlint install the
first time they run. `mise install --include-lazy` fetches everything up front.
Once LLVM is installed, mise sets `LLVM_CONFIG` to the pinned `llvm-config`, so
plain `cargo` and rust-analyzer work in a shell with mise activated (otherwise
use `mise exec -- cargo …`). To use another LLVM 23
build, set `LLVM_CONFIG` yourself; mise leaves an existing value alone.
The native build also uses the host C/C++ toolchain and Python 3, and on macOS
the SDK from Xcode or the Command Line Tools. `cargo build -p tsllvm-frontend`
needs no LLVM.

## Third-party code

The [dependency table](../third_party/README.md) lists the upstream sources,
pins and licenses. The build tasks run `git submodule update --init --recursive`.
Run that command before a direct Cargo build. To update a pin, fetch the new tag
or commit inside the submodule, check it out, then stage the submodule path and
update the table in the same change.

Ryu uses its upstream small-table configuration and builds with the C runtime
as LLVM bitcode. The compiler embeds the sources needed to build foreign
runtime bitcode from an installed release.

The compiler build uses Python 3 to run simdutf's upstream amalgamation
script with UTF-8 and UTF-16 enabled. Clang compiles one implementation
to host LLVM bitcode without a C++ runtime dependency. The provider uses
NEON on AArch64 and the portable implementation for the generic x86-64
target. When realm reachability retains TextEncoder or TextDecoder, the
backend links the provider with the runtime and program before LLVM
optimization. Each constructor has its own link feature, so either
conversion direction can be pruned independently. Precompiled and foreign
runtimes use the scalar C codecs.

Clang compiles the fast_float adapter to host LLVM bitcode. The backend
links it when the program can call an explicit decimal parsing entry
with dynamic input. Foreign and precompiled runtime builds use the C
decimal converter. Release packages include all three dependency licenses.

A dependency that is linked only when a program uses it is compiled to LLVM
bitcode and linked into the same LTO module as the runtime, behind a
link-feature bit in `runtime/abi/tsllvm_link_features.h`. The optimizer can then
inline, internalize and prune across JavaScript, C and Rust. Don't add opaque
archives or runtime CPU dispatch, because both hide which code is reachable.
Choose the instruction set at compile time, and use `target_clones` only on
measured hot kernels. Add a test that the dependency's symbols are absent from
a program that doesn't use it, and a size gate for one that does.

Keep dependency changes in numbered `third_party/patches/<name>/` files created
with `git format-patch` from the submodule commit that changes upstream. To
refresh a patch, rebase those commits onto the new pin and regenerate the
series. Drop a patch when its change lands upstream or becomes unnecessary.
The simdutf build applies its patch to a fresh build-directory copy before
amalgamation. The patch keeps the implementation type concrete through
single-target selection so LLVM can discard the rest of the provider.
When adding or dropping a patch, update the patch list in
`crates/tsllvm-backend/build.rs` and the third-party table. The dependency
checkouts stay at their recorded pins. Ryu and fast_float use upstream
sources without patches.

The Temporal provider builds from the pinned `temporal_capi` source using
`mise run build:temporal`. The task applies the patch in a fresh copy and
uses the pinned Rust dependencies. `mise run build` and
`mise run build:release` embed its LLVM bitcode in the compiler. A direct
Cargo build can set `TSLLVM_TEMPORAL_BITCODE` to that absolute path to
include the provider. Whole-runtime bitcode builds link the provider
bitcode only for applications with observable Temporal. Precompiled-runtime
builds of those applications link a second precompiled runtime object that
contains the Temporal adapter and the provider compiled to native code;
other applications keep the plain precompiled object.

## ICU oracle data

The Intl provider uses the ICU common-data version bundled in the Node
oracle. On Linux x64, run `mise run intl:oracle-data -- /path/to/icudt78l.dat`
with GNU `readelf` installed to extract the verified little-endian source
bundle. The output directory must already exist. Bundle generation is a
toolchain preparation step. Ordinary compiler builds do not use this task.
See the [Intl design](design/intl.md) for version and packaging
details.

To prepare and check the full Linux x64 provider, run
`mise run intl:static-provider -- /path/to/new/provider` followed by
`mise run intl:check-provider -- /path/to/new/provider`. These tasks require
GNU make, binutils, and a native C and C++ toolchain. The build uses two jobs
by default. Pass a job count from one through four as the second argument
and, optionally, a local copy of the checksum-verified ICU source archive
as the third argument. The provider directory contains the sectioned code
archives, a separate archive of C adapters by service, the common-data
object, public headers and ICU license.

Use `mise run intl:service-data -- /path/to/icudt78l.dat en-US,de-DE`
with `icupkg` installed to prepare a NumberFormat-only data object input.
The locale argument accepts a comma-separated base locale list or `all`.
Run `mise run intl:check-provider -- /path/to/provider /path/to/icudt78l.dat en-US,de-DE`
to link and check the selected data against Node. The provider tools
prepare native link inputs for the compiler and focused probes.

`mise run intl:service-data -- /path/to/icudt78.o en-US,de-DE number,date,collator`
builds a native data object for the union of the selected services.
Use `icudt78l.dat` as the output basename to generate the raw data package.
The provider check accepts `--date-only` for a date profile containing
en-US and en-GB and `--collator-only` for a profile containing sv-SE.
Use `--all-adapters` for the combined profile.

To enable the compiler's direct `Intl.getCanonicalLocales` path, generate
the locale-only data object at `lib/locale/icudt78.o` inside the provider.

```sh
mkdir -p /path/to/provider/lib/locale
mise run intl:service-data -- /path/to/provider/lib/locale/icudt78.o all locale
TSLLVM_INTL_PROVIDER=/path/to/provider tsllvm build canonical.js
```

The compiler also looks for `intl-provider` beside its executable. It
requires the pinned Linux x64 provider only for programs using that native
entry point. CI builds the provider separately and compares the
provider-backed fixtures with Node at `-O0` and `-O2`.

Direct default NumberFormat expressions such as
`new Intl.NumberFormat("en-US").format(value)` use
`lib/number/en-US/icudt78.o` inside the provider. To prepare it, run
`mise run intl:service-data -- /path/to/provider/lib/number/en-US/icudt78.o en-US number`
after creating its parent directory. Pass `-C intl-locales=all` to use
the full NumberFormat package at `lib/number/all/icudt78.o`, or supply a
prepared profile named by the comma-separated locale list. The direct
en-US path requires en-US in a restricted profile. DateTimeFormat and
Collator use analogous `date` and `collator` directories. Segmenter uses
`segmenter` and DisplayNames uses `display`. A program with
multiple services uses their comma-separated directory in the order
`number,date,collator,segmenter,display`. Pass the same service list to `intl:service-data`
to prepare the union data object. The CI provider ships `collator,display`
for both `en-US` and `all`.

The CI and release providers include combined `en-US` and `all` data in
`lib/combined/<profile>/icudt78.o`. The driver uses a service-specific
object when available and uses the combined object for other service unions
with the same locale profile.

`Intl.Locale.prototype.getWeekInfo` also uses the calendar's root data. For
programs using Locale alone, prepare `lib/locale-week/icudt78.o` with
`intl:service-data -- <path> all locale-week`. Add `locale-week` as the last
service in a Collator or Segmenter union that also uses week information.
NumberFormat, DateTimeFormat and DisplayNames already include the root data.

NumberFormat calls with dynamic locales or a host-default locale choose
`all` by default. The number data object includes its advertised locale
set. Use `-C intl-locales=...` with a prepared object to select a restricted
set. Its fallback uses a supported host locale, then en-US if present,
then the first advertised locale in byte order.

Differential fixtures can set `// difftest: locale en_US.UTF-8 ja_JP.UTF-8`
to run Node and the generated executable under each listed `LC_ALL` value.
When a fixture also lists `// difftest: tz` values, difftest exercises each
locale and time-zone combination.

## Release compiler

Run `mise run build:release` to link LLVM/MLIR and the host runtime into the
compiler through the `static-llvm` Cargo feature, which also links a static
zstd from the `zstd-sys` crate. On Ubuntu, `mise -E release bootstrap packages apply`
installs the remaining system libraries the release linker needs.
Native executable builds still use a system C compiler driver. Foreign targets
also use Clang 23 and target headers. `mise run package:release` checks dynamic
dependencies and compares a native smoke program with Node outside the build
tree before writing archives and SHA-256 checksum files under `out/release`.

The Linux x86-64 release bundles the pinned ICU provider under
`intl-provider/` next to the compiler. Keep the directory beside the
executable when installing. For local packaging, stage the prepared provider
at `target/release/intl-provider` or set `TSLLVM_INTL_PROVIDER` to its path.
The package task extracts the archive and compares Date arithmetic and
combined Intl output against Node with automatic provider discovery.

The Release compiler workflow uploads packages for Linux x86-64, Linux AArch64,
and macOS Apple Silicon on version tags and manual dispatches. The Linux builds
use Ubuntu 24.04. The Linux release compiler embeds the host RegExp frontend
archive and prepares a cached link input under the runtime cache. Foreign
architecture or libc combinations still use a matching target archive.

## Tasks

CI runs the same `mise` tasks. `mise run ci` covers the core of CI; the
sanitizer, size, descriptor, RSS, benchmark and BigInt-fuzz checks below run as separate
tasks and are selected by changed paths (see [CI selection](#ci-selection)).

| | |
|---|---|
| `mise run ci` | lint, tests, Test262, difftest, async schedules, fuzz and corpus |
| `mise run build` | build the compiler (`target/ci/tsllvm`) |
| `mise run test` | unit tests, the MLIR FileCheck suite, codegen tests |
| `mise run test262` | test262 parse-phase conformance of the front end |
| `mise run test262:exec` | compile and run the Test262 execution suite and check the expected-pass baseline |
| `mise run difftest` | compare `tests/e2e` against Node (NaN-box, -O2 by default); pass `--opt`, `--value-encoding`, `--shard` or fixture paths |
| `mise run difftest:all` | run the differential suite for NaN-box and JSC at both optimization levels |
| `mise run difftest:async` | compare seeded Promise, tick, microtask, and timer schedules against Node |
| `mise run test:gc` | compare a bounded heap workload against Node and report heap statistics, wall time, and executable bytes on Linux |
| `mise run test:native` | workspace tests plus the native I/O cancellation check (`test:host-io`) |
| `mise run difftest:bitcode` | compare the whole-runtime bitcode link path against Node on a fixed fixture set |
| `mise run difftest:asan` | run `tests/e2e` under AddressSanitizer and LeakSanitizer (Linux) |
| `mise run test:fd` / `mise run test:gc-rss` | Linux descriptor counts at idle and exit; peak RSS at 1x and 10x workload lengths |
| `mise run size:check` | check executable sizes after the benchmark smoke and corpus tasks |
| `mise run fuzz:bigint` | compare generated BigInt operations against Node |
| `mise run baseline:check -- <base> <file>` | fail if a pass-list baseline lost entries relative to `<base>` |
| `mise run fuzz` | compare generated programs against Node and reduce divergences to replayable JS fixtures |
| `mise run bench` | verify `bench/*.js` against Node and write timing and size reports to `out/bench.md` and `out/bench.json` |
| `mise run bench:lto` / `mise run bench:heap-census` / `mise run bench:io` | compare LLVM link pipelines; heap census overhead; native io_uring against worker-pool unlink |
| `mise run corpus` | compare real-world programs against Node and report the first unsupported construct per program |
| `mise run profile:frontend` | measure front-end wall time and peak RSS on pinned Babel parser and TypeScript CLI sources on Linux |
| `mise run lint` / `mise run fmt` | rustfmt, clang-format, clippy |
| `mise run generate` | regenerate the checked-in Unicode and Intl tables |

`cargo build -p tsllvm-frontend` builds the front end library (parse, check,
lower to `dyn` MLIR) without LLVM. Its build script preprocesses the intrinsic manifest with the C compiler the
`cc` crate selects (`CC` and the usual `cc` variables apply) and checks the
generated IDs against the C enums.

Replay a single corpus case with a CI compiler artifact using
`mise run --skip-deps corpus -- --case d3-bisect --tsllvm /path/to/tsllvm`.
Repeat `--case` to select multiple program IDs. A focused replay writes its
report to stdout and exits with status 1 if a selected program fails to match
Node. Full corpus runs own the reports in `out/` and baseline updates.
Downloaded and cached corpus sources must match
the SHA-256 checksums in the corpus manifest.

Run `mise run profile:frontend -- --tsllvm /path/to/tsllvm --work-dir /path/to/scratch`
with GNU time and GNU timeout. The task verifies the npm archive digests, stages
the two unmodified inputs and measures `build --emit=dyn --time-phases` one input
at a time. It reports the input size, exit status, wall time, peak RSS, available
phase timings, ErrorFlow counters and diagnostics as JSON. `--timeout-seconds` changes the per-input
60-second limit. A timed-out command has exit status 124 and may have no final
phase record.

On Ubuntu x86-64, `mise -E cross bootstrap packages apply` installs the AArch64
and musl tools, and `mise run test:native:cross` adds cross-target object and
executable emission to the workspace tests, as CI does. Elsewhere, set
`TSLLVM_TEST_AARCH64_SYSROOT` or `TSLLVM_TEST_MUSL_SYSROOT` (with the matching
`*_REGEXP_ARCHIVE`) to enable those tests.

## Contributing

Edit `crates/build_support/Declarations.td` and its runtime ABI include when
changing shared declarations. Run `mise run generate:declarations` after an edit
to those declarations or the Dyn ODS. The generated C views and Rust projections
are checked in so frontend and RegExp builds can run without LLVM. Backend lint
reads the declarations and MLIR ODS with `llvm-tblgen --dump-json` and reports
stale files.

Check [open issues](https://github.com/Rajaniraiyn/tsllvm/issues) and
[milestones](https://github.com/Rajaniraiyn/tsllvm/milestones) before starting a change.
Use a sub-issue when a deliverable can be implemented and verified independently,
and use GitHub's dependency link when another issue must land first. Include the
relevant design and how to verify the work.

Use the [pull request template](pull_request_template.md) to describe what changed,
why, how it was tested, and which design it follows.

Put each fully fixed issue on its own line as `Closes #123` in the PR body.
For partial work, use `Refs #123` and say what remains. Close the parent issue
when its sub-issues and acceptance criteria are complete. In a stack, GitHub
recognizes closing keywords in PR bodies when the PR targets the default
branch. For a child PR targeting another branch, link the issue manually in
the PR's Development sidebar and verify closure after landing the stack.

When squash-merging a stack parent, keep its remote branch while an open pull
request targets it. Run `gh stack sync` or rebase and retarget the open children
to their new bases. Check `gh pr list --base <old-branch> --state open` on GitHub
and delete the old branch once the list is empty.

## CI selection

`ci-ok` is the required check. The `plan` job compares the tested tree with
the pull request base and selects checks from the changed paths. The
`ci-ok` job summary lists the selection and each result. Every selected job
must succeed, including jobs that depend on the compiler artifact.
`frontend` and `workflows` are not selected: they start alongside `plan` on
every event that runs CI, so formatting, Clippy, unit test and actionlint
results arrive within about a minute.

| Changed paths | Checks |
| --- | --- |
| Markdown under `docs/` or `research/`, `README.md` or `conformance/README.md` | Only `frontend` and `workflows` |
| Test262 scripts and inputs | The affected parse and/or execution checks. Execution has the pinned Intl provider for reachable built-in locale methods. |
| `conformance/corpus.txt` | Compatibility, including a full corpus comparison against Node |
| `tests/e2e/` | Difftest and FileCheck if a RUN command uses the fixture or its package. Executable size probes also run compatibility. |
| `tests/filecheck/` or `crates/tsllvm-backend/tests/mlir/` | FileCheck, plus any focused coverage selected by the fixture path |
| `bench/`, `scripts/bench.ts` or `scripts/typed-bench.ts` | Benchmark suite |
| Compiler, runtime, build configuration, workflows, and other paths | All checks |
| RegExp implementation and fixtures | The normal path checks plus all `built-ins/RegExp/` execution variants with the pinned Intl provider |
| Atomics implementation and fixtures | The normal path checks plus all `built-ins/Atomics/` execution variants with the pinned Intl provider |
| Intl implementation and provider fixtures | The normal path checks plus the `1/4` sample of `intl402/` Test262 across two partitions with the pinned provider |
| Runtime sources or driver runtime build and link code | The normal path checks plus Linux e2e with AddressSanitizer and LeakSanitizer |

Mixed changes take the union. Missing change information selects all checks.
Difftest, compatibility and provider-backed Test262 jobs stage the pinned
provider beside the compiler. The weak-collection stress pass uses the same
provider as the main Test262 pass. The dedicated Intl job runs the
provider-specific fixtures.
Pushes to `main` always select all checks.
Main pushes share the `ci-main` concurrency group. The running workflow
finishes, and each new push replaces any pending run. The next run checks
the latest tree and covers the commits that landed since the previous run.
If a batch fails, bisect the commits since the last green main run.

Draft PRs run no jobs, so set labels on a draft and then mark it ready; the
`ready_for_review` run uses them. Every PR event shares the PR's concurrency
group, so a new push or a switch back to draft cancels CI in progress. Adding
a label other than `ci:*` or `main-fix` runs nothing. Adding one of those to a
ready PR restarts CI with the new labels. To test a draft, add `ci:run` or
dispatch CI with `gh workflow run ci.yml --ref <branch>`, which plans from the
branch's open PR and its labels, or runs all checks without one. Automatic runs
test the PR merge commit.

| Label | Effect |
| --- | --- |
| `ci:run` | Run CI on a draft. |
| `ci:full` | Select all checks and use the full main matrices regardless of paths. On a draft, also use `ci:run` or dispatch. |
| `ci:test262-wide` | Select Test262 execution and run the `1/8` sample across eight partitions. |
| `ci:skip-test262` | Skip Test262 parse and execution, including a wide sample. `ci:full` takes precedence. |
| `ci:bench` | Add the benchmark suite. |
| `main-fix` | Let automatic PR CI run while main is red. Adding the label triggers a new run. |
| `ci:survey` | Run the real-project survey workflow (`project-survey.yml`). |
| `ci:census` | Run the specialization census workflow (`specialization-census.yml`): compile the benchmarks, corpus and survey with `--print specialization` and merge the tables. |

If the newest completed, non-cancelled push CI run on `main` failed, automatic
PR CI skips the selected jobs and fails `ci-ok` with the failing commit SHA.
Rerun after main is green, or use `main-fix` for a repair PR. Head branches
starting with `infra/main-fix` also bypass the guard. If the Actions API
lookup fails, CI uses normal job selection.

Each stacked PR selects checks from GitHub's diff against its own base
(`gh pr diff --name-only`), so a layer reruns only what it changes and lower
layers' checks stay on their own PRs. The compiler package cache reuses builds
with matching inputs.

Heap and weak-collection runtime changes add a focused Test262 pass to the
first execution shard. Its report gives baseline gains and losses for
WeakRef, FinalizationRegistry, WeakMap and WeakSet with GC stress enabled.

- `frontend` runs formatting, Clippy, oxlint, and Rust and Node unit tests.
  It runs without LLVM. `test262-parse` checks parse conformance with the
  `compiler` artifact.
- `native-tests` runs C/C++ formatting, backend Clippy and Cargo workspace
  tests with the CI profile, including AArch64 object emission.
- `compiler` supplies downstream jobs with the compiler, its embedded
  runtime bitcode, `tsllvm-opt`, FileCheck and their shared libraries.
- `filecheck`, `difftest`, `compatibility`, `test262-exec` and `bench` use
  that artifact. Difftest runs with hints off, on and deliberately wrong.
  Ordinary PRs run one fixture half in each encoding and optimization
  combination. The halves are assigned so each fixture runs in both encodings
  and at both `-O0` and `-O2` across the four jobs. Main, `ci:full` and runs
  without changed paths run both halves in each combination.
  Compatibility runs seeded program and BigInt
  fuzzing, async schedule comparisons, the optimized-bitcode smoke, the
  benchmark smoke, the heap ceiling check, the corpus,
  and conformance and executable size gates.
  Difftest comparison has five minutes and the String facts check has two.
  Compatibility has separate step limits, including three minutes for the
  heap check and two for the corpus. Both jobs allow five additional minutes
  for checkout, tool and artifact setup, and cleanup.
- `workflows` runs actionlint.
- `runtime-asan`, `runtime-rss`, `runtime-fd` and `intl-runtime` run
  `difftest:asan` in four shards, `test:gc-rss`, `test:fd` and
  `intl:runtime-check`. Path selection adds them to the compiler checks.
- `ci:bench` adds the standalone RegExp emitter benchmark to `native-tests`.

Ordinary PR Test262 execution divides the fixed `1/32` sample into four
partitions. Main, `ci:full`, runs without changed paths and Test262 input
changes use the `1/16` sample across eight partitions. A deterministic fifth
of each sample runs at `-O2`, and the rest runs at `-O0`. Expected-pass variants
inside the sample always run at `-O2`. The daily full run checks entries outside
the sample, so PR cost stays flat as the baseline grows. Pull requests also
check for removed baseline entries. To reproduce a partition, run
`mise run test262:exec -- --shard 1/32 --partition 2/4 --opt 0 --optimized-sample 1/5`.

The daily and manually triggered **Test262 execution** workflow covers every
variant at `-O2` across 32 partitions with the pinned Intl provider and at most
eight runners active at once. Each PR and full-run partition uploads its JSON
and Markdown reports.
Execution steps have five minutes for the standard sample, eight for wide
and focused shards, and 58 for full-run shards. The weak-collection stress
step has its own three-minute budget. Job timeouts allow five additional
minutes for checkout, tool setup, artifact restores, and report upload.
Test262 CI reports include per-variant phase timings in nanoseconds. Pass
`--time-phases` to the runner to include these locally. Fresh builds report
front end, MLIR parsing and passes, runtime bitcode preparation, load and link,
LLVM translation and optimization, code generation, and system linking. The
runner records compiler and executable wall times, plus total runner wall
time and build cache hits. `tsllvm build --time-phases` writes the compiler
phase record to stderr, including when a compilation returns an error.

On `main`, the daily or manually dispatched full run also compares the
real-world corpus against Node. Each successful suite can add new passes
to one pull request from `infra/test262-baseline`. The body shows the old
and new pass counts and the largest gains by Test262 directory or corpus
group. Test262 updates require all 32 reports at `-O2` for the pinned
revision. Corpus updates require a complete report with no Node oracle
failures. A suite must preserve every existing pass to update its baseline.
The proposal starts at the tested commit. If `main` advances, a suite can
still publish while that commit is in main's history and its baseline and
execution inputs match. Suite unit tests can change during the run. A retry
reuses the proposed commit when both the tested commit and passing sets
match. To request a refresh, use
`gh workflow run test262-exec.yml --ref main`.

The updater uses the built-in Actions token and requires the repository
setting **Allow GitHub Actions to create and approve pull requests**. It dispatches
`CI` on the proposed commit, and CI publishes its `ci-ok` result as a
commit status on the PR head. The baseline PR follows the usual review
and merge process.

Executable-size gates use byte budgets that leave headroom for ordinary
build variation. Update those budgets deliberately when an optimization
changes the project's size targets.

Locally, pass test path prefixes to focus an execution run, or run the full
suite with `--update-baseline` to record newly passing variants after checking
all existing entries in `conformance/test262-exec.txt`. Local builds and
unsupported diagnostics are reused from `.cache/test262-exec/`. The cache key
includes the compiler, source, optimization level, Intl provider archives and
objects, and the RegExp archive selected by the driver's host lookup.

The parse baseline lists expected failures. Front-end CI fails when a known
parse failure starts passing, so the PR that fixes it also removes it from
`conformance/test262-parse.txt`.

The execution runner covers runtime and resolution negatives. Script variants
use `tsllvm build --script` for the ECMAScript script goal. The parse runner
covers early errors. Execution still concatenates harness text with the test.
Module runs stage the suite's source paths so imports can reach ordinary
tests as well as fixtures. A build attaches the harness to its own entry.
Script assignments resolve the left-hand binding before evaluating the
right-hand side. The Node-compatible module and eval paths follow V8's
late lookup when a right-hand side creates a previously missing global.
The runner requests the Test262 host with `--test262-host`. The host supplies
`$262.global`, `$262.createRealm`, `$262.detachArrayBuffer`, and
`$262.evalScript` for statically resolved source. Its `gc` hook currently throws. Explicit collection from a
JavaScript call still needs active-frame root publication. Separate harness
evaluation still requires additional host support. Async tests use a JavaScript `print` hook that forwards the
completion marker to stdout.

The Test262 host leaves unhandled Promise rejections nonfatal, as V8's
Test262 runner does. Synchronous uncaught exceptions and async completion
checks still determine the result. The Node differential oracle for
Test262 host fixtures uses `--unhandled-rejections=none`.
[V8 Test262 runner](https://chromium.googlesource.com/v8/v8/+/3d107a1d229b6b9513892a13169457e0464f2e5d/test/test262/testcfg.py#223).

Only `main` writes shared CI build and tool caches. Every third-party action
is pinned to a commit SHA.

CodeQL (`.github/workflows/codeql.yml`) analyzes every language on pushes to
`main` and weekly. A pull request analyzes only the languages whose files it
changes (`scripts/codeql-plan.ts`): Actions for `.github/` YAML, C/C++ for
runtime and backend sources, JavaScript/TypeScript for scripts, Rust for
crates and Cargo manifests. Paths excluded by `.github/codeql/codeql-config.yml`
select nothing. Changes to the CodeQL configuration, or a failed diff lookup,
select every language. For each skipped language the PR uploads an empty
analysis (`.github/codeql/empty.sarif`) under the same category, so code
scanning finds every configuration that `main` has and reports "No new
alerts" instead of a missing-configuration warning. These uploads go to the
PR merge ref and leave alerts on `main` untouched.

The compiler job checks for an exact package cache hit before installing LLVM.
The key covers the runner OS, architecture and image version, the build
configuration and inputs, and the versioned toolchain setup. Fixture and
documentation changes keep the key stable. Crate integration tests are also
excluded from the package key. A matching tarball includes the
compiler and its LLVM libraries, and is uploaded as the current run's artifact
so all consumers use the same package. A miss builds from source. In-repository
PR runs can also save the package to their own merge-ref cache for reruns.

On a miss, the compiler, `native-tests` and `lint-backend` jobs compile the
backend C++ through sccache (`.github/actions/cpp-cache`). The Rust cache
drops workspace crates, so the backend build script reruns in every job; with
sccache it recompiles only translation units whose preprocessed source
changed. The compiler job saves the object cache, from `main` for everyone and
from in-repository PRs for their own reruns, and the other two jobs restore
it.

In a representative full [PR run], the compiler job took 161 seconds,
including 113 seconds building the compiler and 18 seconds setting up LLVM.
A package hit skips those steps, the Rust toolchain and dependency cache
restores, and packaging. It still transfers the approximately 97 MB artifact.

[PR run]: https://github.com/Rajaniraiyn/tsllvm/actions/runs/46439465903

The scheduled benchmark downloads the same compiler artifact used by CI.
The Test262 fixture job prepares one pinned archive for the parse job and
execution matrix. The Intl provider cache includes the verified data profiles
shipped with the provider.

## Which language for what

Pick per component by how much of LLVM, MLIR and the platform it needs to reach. It's not a matter of preference.

| Component | Language | Why |
|---|---|---|
| MLIR dialects, passes, interfaces, lowering, LLVM codegen, ORC JIT, GC strategy / stack maps, translation hooks | **C++** | MLIR/LLVM's native API surface. ODS/TableGen, interfaces and pass infrastructure have no complete binding in any other language. |
| Runtime (values, strings, heap, RC/GC, console/host) | **C** (C++ where templates pay off) | It's compiled by clang-23 to bitcode and optimized *together* with the program, so the fast paths inline into generated code. This works only with a compiler on the same LLVM version. |
| Front end, module graph, driver, caches | **Rust** | oxc (parser, semantic, and possibly tsrs later) lives there. |
| Dev scripts | **TypeScript on Node** | No build step, and Node is also the oracle. |
| Zig | only where it's the best tool for a concrete job | Zig bundles its own LLVM, so Zig code can't share bitcode or LTO with LLVM 23 modules, and it can't link against the libstdc++-built MLIR. It could still own a separately linked component, for example a cross-target libc/link layer, if we bring cross-compilation back. |

Crossing a boundary means a small C ABI, like `tsllvm_compile` in `crates/tsllvm-backend/cpp/Backend.cpp`. When a feature needs more of the LLVM/MLIR API, write that part in C++ instead of wrapping APIs through FFI.

## Value encodings and benchmarks

`tsllvm build input.js -o app -C value-encoding=jsc` selects a JSC-style layout
with raw string pointers and an offset for IEEE-754 doubles. The default,
`-C value-encoding=nanbox`, uses raw doubles and tags strings and immediates in
NaN space. Both variants are defined in `runtime/abi/tsllvm_value.h`.

`mise run bench -- --runs 21` sets the number of fresh-process samples per mode.
The report includes startup, compile wall time, executable size and checksums.
Use `-C hot-cold-splitting=on` to compare LLVM's cold-region outlining with
the default pipeline. The pass runs after the main optimizer at `-O1` and
higher, including `-Os` and `-Oz`.
`bench/typed/` holds annotated TypeScript copies of `bench/class-layout.js`
and the pinned Octane Richards and DeltaBlue sources. They add types only.
`mise run bench:typed-check`, which `mise run bench` also runs first, strips
each copy with Node's `module.stripTypeScriptTypes` and fails unless the
result equals the JavaScript after whitespace normalization.
Set `TSLLVM_DISABLE_INT32_SWITCH=1` when compiling to compare literal int32
switch dispatch with the general strict-equality search.
Benchmarks with a same-name `.c` file also report a C reference built at
`-O2` using `--cc`, `CC`, or `cc` in that order. Its output must match Node
byte for byte. The C references use native storage and arithmetic specific
to each workload. Their timings show the cost of the same computation when
these representations and effects are known ahead of time.
The compatibility job runs `mise run size:check` after the benchmark smoke
and corpus. Its summary tracks default-linked executable bytes with limits for
hello world, dynamic and wrapped console output, a private field loop, both
smoke benchmarks in each encoding, and the Euclid corpus program. These
limits are fixed budgets, so passing
measurements do not automatically lower them.

Default executable and shared library links discard DWARF from native inputs.
Use `-g` or `-C debuginfo=1` to preserve debug information.
At `-Oz`, the LLVM pipeline runs MergeFunctions and enables the machine
outliner on supporting targets. Targets that normally leave outlining off
use LLVM's conservative cold-code policy. To measure the passes independently, pass
`-Xllvm -tsllvm-merge-functions=false` or
`-Xllvm -enable-machine-outliner=never`.
The benchmark workflow runs on a weekly schedule and on manual dispatch.
Manual runs can select a benchmark glob and supply a baseline MLIR pipeline.
The runner alternates baseline and default executables on the same runner in
both encodings and checks their output against Node. Both of those builds
keep all built-ins because an explicit pipeline disables reachability
pruning. The ordinary release measurements still use pruning. For example, compare
direct and outlined closure argument loads with the baseline pipeline
`builtin.module(canonicalize,tsllvm-split-suspensions,tsllvm-localize-entry-slots,mem2reg,canonicalize,cse,tsllvm-lower-to-llvm{inline-argument-loads=false})`.
Omit `tsllvm-localize-entry-slots` in a baseline pipeline to keep private
entry bindings in global storage for comparison.

## TypeScript optimization hints

Set `TSLLVM_HINTS=on` for `tsllvm build`, `tsllvm run` or `tsllvm emit-mlir`.
Explicit scalar annotations and assertions are read from oxc’s AST. The
optional `npm:tsrs` tool in `mise.toml` supplements them with checker
predictions. The compiler starts a one-shot Node adapter, and the SDK launches
the native checker in its own process to isolate its fixed 32 GiB virtual
arena. The adapter queries the input file with single-file defaults and
converts SDK offsets to UTF-8 byte spans. TypeScript diagnostics do not gate
compilation.

Hints are off by default. Set `TSLLVM_HINTS=ast` to use explicit annotations
without starting the checker. A missing or failed checker leaves AST
predictions available on TypeScript inputs. `TSLLVM_HINTS=lie` applies the
lie generator of every hint family. `TSLLVM_HINTS=lie:<family>` applies one,
so a regression points at its family: `scalar` predicts Number at every
eligible site, including untyped and nonnumeric operands; `property` predicts
an impossible slot; `element` predicts an impossible element kind; `enum`
predicts the other category (String for a numeric enum). A new family must
register a lie generator in `crates/tsllvm-frontend/src/hints.rs`, or a unit
test fails. `node scripts/difftest.ts --hints lie:<family>` checks one family's
output against Node. The subtraction specialization
checks the representation of both operands and calls the generic operation
on a guard miss. `mise run bench -- --filter hinted-subtraction.js` compares
the guarded and generic paths in both value encodings and checks their output
against Node. A bounded leaf with numeric parameter and return
predictions can also use a guarded f64 entry. Run
`mise run bench -- --filter 'annotated-arithmetic.{js,ts}'` to compare the same
workload with and without annotations, including AST-only hint mode. The
jitless Node sample uses the paired JavaScript input because the TypeScript
stripper requires WebAssembly. Homogeneous
ambient enums can provide Number or String predictions. Runtime enum
declarations require TypeScript transformation and produce a compile error
under the Node type-stripping contract. The corpus report compares selected
TypeScript workloads with hints off, AST-only and checker-assisted hints.
Each variant is compared against Node, and its report records single-sample
compile and run times and executable size.

## C library builds

Static library builds archive a position-independent object with the reachable
runtime linked in. On Linux, they also include native RegExp archive members
when the object needs runtime pattern compilation. Shared library builds
use the target C compiler driver and preserve the generated C symbols as
optimization roots.
Both emit a C header. See [C exports](product.md#c-exports) for signatures and
consumer requirements.

## Module builds

`tsllvm build src/main.ts` resolves the source graph at build time and links it
into one artifact. The chosen import and require conditions use Node's defaults.
Module diagnostics show the failing source location and the chain from the
entry point. `import.meta.url`, `import.meta.filename`, and `import.meta.dirname`
refer to the source module at build time.

Dynamic `import()` resolves literal specifiers, finite string alternatives, and
relative template or concatenation patterns bounded to files in the package
(D11). A missing statically selected dependency or an unbounded specifier is a
build error. A resolved import evaluates through the native module cache and
returns a Promise for the module namespace. In a graph with top-level
await, the Promise waits for the target cycle root to finish evaluation.
Dynamic import attributes require further module support.

Group standalone fixtures and fixture packages by feature under `tests/e2e`.
A directory with one `main.js`, `main.mjs`, `main.cjs`, `main.ts`, `main.mts`,
or `main.cts` entry runs as one package. Keep its dependencies
beside the entry, including any package metadata. Directories beginning with
`_` are skipped during discovery and can hold FileCheck inputs. Pass a feature
directory to `mise run difftest -- tests/e2e/arrays` to run its fixtures.

## Differential fuzzing

`mise run fuzz` runs 100 consecutive seeds by default. Pass `--seed N --cases 1`
after `--` to replay a seed. Each seed runs a generated program and a separate
uncaught-error case. Seeds cycle through `-O0`, `-O2`, NaN-box and JSC, with
optional overrides via `--opt` and `--value-encoding`. Both executables run in
`America/Los_Angeles` so Date cases can cover daylight-saving transitions.

A divergent run prints its seed and writes a reduced JavaScript fixture under
`out/fuzz/`. The reducer deletes blocks and statements while preserving their
declaration dependencies and the observed failure signature. For a stdout-only
mismatch, it preserves the first pair of differing records byte for byte.
The fixture records the Node version, platform and compiler options. Use
`mise run difftest -- --opt 0 --value-encoding jsc out/fuzz/<fixture>.js`
with the options recorded in the fixture header to replay it directly. CI runs
four seeds and caps comparison and reduction at 45 seconds.

Fuzz, difftest, the async schedule runner, and the corpus runner report the
first differing output record with a one-based line number and a zero-based
byte offset. Invalid UTF-8 is shown in hex.

To sweep 256 consecutive seeds in each value encoding against current main,
run `gh workflow run ci.yml --ref main -f fuzz-sweep=true`. This dispatch
selects the compiler, Intl provider, and compatibility fuzz shards. Download
the `fuzz-*` run artifacts for reduced fixtures when a shard finds a mismatch.

## The oracle

The difftests compare against **Node.js**, because Node is the behavior tsllvm promises to match. The same Node also runs the dev scripts, so the project needs just one JS runtime. Bun was evaluated and rejected as the oracle: on our own fixtures it departs from ECMA-262. It rejects sloppy-mode duplicate parameters and reports `const` reassignment as an early error, and its `util.format` differs from Node's.

An FFI differential fixture with `// difftest: ffi-library name` builds the
sibling `name.c` into a shared library and an archive once per shard before
parallel compilation. Each case gets copies in its scratch directory. CI
compares Node's `dlopen` result with tsllvm's loader and both native link modes.

Use `// difftest: script` for fixtures that exercise script-global bindings.
tsllvm builds them with `--script` and Node evaluates them with `-e` under
the CommonJS input goal. `// difftest: disallow-string-codegen` adds Node's
`--disallow-code-generation-from-strings` flag for fixtures that check that
host policy. `// difftest: compare-merged-output` compares writes across
stdout and stderr in order, with the process ID in Node-style warnings
removed from the comparison.

## Toolchain policy

The toolchain is frozen at Rust 1.100.1, LLVM/MLIR 23 and Node 26. Upgrades are deliberate PRs that change one pin at a time.

## Deterministic Math tests

`Math.random` seeds from system entropy by default. Set
`TSLLVM_RANDOM_SEED=42` on the generated executable to use the same sequence
as the pinned Node release with `--random-seed=42`. A differential fixture
can select this mode with a `// difftest: random-seed 42` comment.

The runtime includes a C port of the [pinned V8 fdlibm
implementation](https://github.com/nodejs/node/blob/v26.13.1/deps/v8/src/base/ieee754.cc).
The [V8 license](../runtime/LICENSE.v8) and the Sun Microsystems notice in
the source apply to the port. For general powers, Node's default V8
configuration uses the platform's `pow` with ECMAScript edge cases handled
separately. Math folds the platform-independent cases and evaluates general
powers in the executable.
