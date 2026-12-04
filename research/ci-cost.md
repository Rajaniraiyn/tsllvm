# CI cost and latency, 2026-12-04

Measured from the Actions API for the 200 most recent `CI` workflow runs,
created between 2026-12-03 18:47 and 2026-12-04 10:05 UTC (15.3 hours):
154 pull-request runs, 43 pushes to `main` and 3 dispatches. Jobs come from
`runs/{id}/jobs?filter=all`, so earlier attempts of rerun workflows are
included. The other workflows are measured over the 300 most recent runs of
any workflow (2026-12-03 20:49 to 2026-12-04 10:04).

"Runner minutes" are the sum over jobs of the job duration rounded up to a
whole minute, which is how GitHub bills private repositories. The repository
is public, so GitHub-hosted standard runners are not billed. The costs that
do bind are the concurrent-job limit (queueing), the 10 GB cache limit and
wall time.

## Totals

| | Runs | Runner minutes |
|---|---:|---:|
| PR runs that succeeded | 50 | 4,828 |
| PR runs cancelled by a newer push | 40 | 3,496 |
| PR runs cancelled on the same head SHA (label or ready-for-review restart) | 25 | 73 |
| PR runs that failed | 26 | 3,180 |
| Push runs on `main` (13 green, 5 red, 25 pending runs replaced) | 43 | 2,779 |
| Dispatch | 3 | 415 |
| **CI total** | 200 | **14,840** |
| CodeQL (97 runs, 4 languages each) | 97 | 972 |
| Release, project survey, scheduled bench and Test262, cache cleanup | | ~900 |

Reruns: 25 runs had a second attempt. Their earlier attempts used 1,614
runner minutes; the final attempts used 2,415. 14 runs stopped at `plan`
because `main` was red.

## A typical green PR run

| | Median | p90 |
|---|---:|---:|
| Wall time from push to `ci-ok` | 26.1 min | 39.4 min |
| `plan` finished | 35 s | |
| First test job finished (`frontend`, `workflows` or `test262-parse`) | 99 s | |
| Runner minutes | 95 | 158 |
| Longest single-job queue in the run | 412 s | 862 s |

The last job before `ci-ok` was `runtime-asan` in 23 of 48 green PR runs
(median duration 901 s, finishing 27.6 min after the push) and `bench` in 16
(496 s, 22.2 min). Green pushes to `main` took 23.6 min median wall and 142
runner minutes.

Queueing: jobs that wait on the compiler (difftest, filecheck, Test262)
waited a median 88 s for a runner after becoming ready, 385 s at p75 and
705 s at p90 (1,513 jobs). The repository ran 30 or more jobs at once for 26%
of the window and peaked above 80.

## Per job

Durations in seconds, median over jobs that succeeded or failed. Setup is
"Set up job" plus checkout; tools is the `mise` action; restore is the Rust
or Test262 cache; artifact is the compiler and Intl provider downloads.

| Job | Jobs | Median | p90 | Queue | Runner min | Setup | Tools | Restore | Artifact | Work |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| runtime-asan (2 shards) | 146 | 839 | 1149 | 141 | 2,207 | 5 | 8 | 0 | 11 | 799 |
| difftest (4 or 8 jobs) | 553 | 153 | 249 | 124 | 1,848 | 5 | 5 | 0 | 12 | 119 |
| test262-exec (4 or 8 partitions) | 629 | 165-243 | 247-533 | 49-135 | 2,954 | 3-7 | 4-5 | 3 | 8-16 | 138-214 |
| bench | 108 | 466 | 621 | 122 | 970 | 5 | 4 | 0 | 6 | 442 |
| filecheck (3 shards) | 361 | 120 | 167 | 117 | 948 | 9 | 4 | 0 | 6 | 90 |
| native-tests | 120 | 446 | 564 | 20 | 924 | 9 | 33 | 6 | 0 | 358 (+31 apt) |
| compatibility | 117 | 230 | 283 | 71 | 534 | 5 | 4 | 1 | 9 | 196 |
| compiler | 127 | 234 | 300 | 15 | 508 | 10 | 32 | 4 | 0 | 180 |
| lint-backend | 125 | 199 | 239 | 27 | 495 | 9 | 34 | 4 | 0 | 140 |
| intl-provider | 131 | 151 | 227 | 10 | 323 | 3 | 2 | 0 | 0 | 128 |
| test262-intl (2 partitions) | 71 | 94-438 | 474-533 | 41-61 | 389 | 3-7 | 4 | 3 | 10-17 | 55-378 |
| runtime-rss | 86 | 77 | 88 | 184 | 176 | 4 | 4 | 0 | 6 | 51 |
| plan | 148 | 17 | 30 | 5 | 155 | 5 | 4 | 0 | 0 | 4 |
| frontend | 126 | 51 | 64 | 20 | 153 | 4 | 17 | 5 | 0 | 20 |
| workflows | 130 | 13 | 56 | 15 | 148 | 5 | 4 | 0 | 0 | 1 |
| test262-parse | 113 | 27 | 49 | 118 | 134 | 6 | 4 | 2 | 6 | 4 |
| runtime-fd | 83 | 30 | 45 | 187 | 91 | 4 | 3 | 0 | 4 | 13 |
| intl-runtime | 48 | 58 | 71 | 42 | 66 | 6 | 4 | 0 | 13 | 23 |

Setup, tool installs, cache restores and artifact downloads are 20-40 s per
job. Only `native-tests`, `lint-backend` and `compiler` (on a miss) pay more
than 30 s for tools, because they install LLVM from the conda cache.
Checkout with `submodules: recursive` costs 9-10 s against 3-5 s without.

Package caches:

- The compiler package hit in 22 of 125 builds (18%). A hit takes 30 s; a
  miss builds for 251 s. Most PRs change crates or runtime sources, so misses
  are expected.
- The Intl provider hit in 65 of 131 builds (50%). A hit takes 37 s; a miss
  rebuilds for 198 s. The key includes all of `mise.toml`, so any task edit
  rebuilds the provider, and only `main` saves it, so PRs that change the key
  rebuild it on every push. Eight distinct provider keys were cached in 18
  hours.

## CodeQL

Every PR and push ran four analyses (`actions`, `c-cpp`,
`javascript-typescript`, `rust`) regardless of the changed paths. Median
durations: Rust 254 s, C/C++ 120 s, JavaScript/TypeScript 79 s, Actions
58 s. Default setup is not configured; `.github/workflows/codeql.yml` is the
only CodeQL configuration. No branch ruleset or protection requires it.

## Cache storage

At 10:10 UTC the cache held 100 entries, 10.2 GB, at the 10 GB limit; the
oldest unaccessed entry was 18 hours old.

| Prefix | Entries | Size |
|---|---:|---:|
| `ci-compiler` | 29 | 4.25 GB (22 from `main`, 7 from PR merge refs) |
| `v0-rust` (rust-cache: frontend, clippy, native-tests, build) | 13 | 2.43 GB |
| `mise` | 6 | 2.00 GB |
| `intl-provider` | 8 | 1.24 GB |
| `codeql-trap` | 42 | 0.58 GB |
| `test262`, `corpus` | 2 | 9 MB |

Every push to `main` that changes compiler inputs saves a 148 MB compiler
package, so `main` alone adds about 2.5 GB a day. Least-recently-used
eviction removes those first; the `mise` and current Rust caches were
accessed within the hour and survived.

## Repeated work on identical inputs

- 8 of 31 pushes to `main` that came from a merged PR tested exactly the tree
  the PR's last green run had tested (the PR's merge base was the push's
  parent). Those 8 push runs used 1,081 runner minutes. The other 23 landed on
  a `main` that had moved since the PR's last run.
- 36 PR head SHAs ran more than once; the 38 extra runs used 764 runner
  minutes. Most are label restarts and reruns after a red `main`.

## Failures

Failed jobs by step, all runs: Test262 execution 98, `ci-ok` 61 (follows
another failure), difftest 27, `plan` 14 (red `main` guard), FileCheck 14,
Intl Test262 7, bench 6, native-tests 8, lint-backend 3, frontend 2,
compiler 2, compatibility 4, runtime-asan 1.

## Method

Runs: `gh api repos/Rajaniraiyn/tsllvm/actions/workflows/ci.yml/runs`, two
pages of 100. Jobs and step timings: `gh api
repos/Rajaniraiyn/tsllvm/actions/runs/{id}/jobs?filter=all`. Queue is job
`started_at` minus `created_at`. Wall time is `ci-ok` completion minus run
creation. A push matches a PR's tested tree when the base in the PR plan
job's checkout log ("Merge X into Y") equals the push commit's parent.
Caches: `gh api repos/Rajaniraiyn/tsllvm/actions/caches`.
