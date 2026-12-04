# Real-project readiness survey (2026-12-04)

- tsllvm: main at `501b7ec7a` (the survey branch adds only the harness; the CI compiler cache key matched main's).
- Runs: [47301541496](https://github.com/Rajaniraiyn/tsllvm/actions/runs/47301541496) (the numbers below), with [47300095800](https://github.com/Rajaniraiyn/tsllvm/actions/runs/47300095800) as a repeat and [47302972691](https://github.com/Rajaniraiyn/tsllvm/actions/runs/47302972691) for the superstruct crash detail. The `project-survey` artifact has the JSON and Markdown.
- Runner: GitHub-hosted `ubuntu-24.04`, 4 vCPU, 16 GB. Node v26.13.1. Default build (`tsllvm build`, `-O2`, nanbox); matched programs are rebuilt with `-C value-encoding=jsc`.
- Limits per process: compile 300 s (600 s for stretch projects) and 8 GB; runs 60 s (120 s for scaled runs) and 4 GB. Each process runs in its own systemd scope (`MemoryMax`, no swap).
- All numbers are single CI-runner measurements. Matched programs use the median of three runs; scaled and server runs are single runs. Wall time is bash `EPOCHREALTIME` around the process, CPU is user+sys from bash `times`, peak RSS from GNU time.

## Method

45 pinned projects ([manifest](../scripts/project-survey-manifest.ts), [lock](../conformance/project-survey/lock.json), [drivers](../conformance/project-survey/drivers)): npm packages with their full dependency trees as published, and TypeScript projects from GitHub. Each has a driver that exercises real API surface and prints deterministic output. The harness runs the driver under Node, builds it with tsllvm, runs the executable, and compares stdout, stderr and exit status. Tier 2 builds the `.ts` sources; its Node oracle runs `typescript` 6.0.3's CommonJS transpile of the same files, and the harness also builds that transpile with tsllvm to separate TypeScript-specific blockers from the rest. Node succeeded on all 45 drivers.

tsllvm stops at the first diagnostic, so each failing project has exactly one known blocker. A project unblocked by one fix may stop at a later one.

## Headline

| Tier | Attempted | Compiled | Ran | Matched Node |
| --- | ---: | ---: | ---: | ---: |
| 1 libraries | 23 | 8 | 8 | 8 |
| 2 TypeScript sources | 5 | 1 | 1 | 1 |
| 3 applications and tools | 13 | 0 | 0 | 0 |
| 4 long-running | 4 | 3 | 3 | 3 |
| **Total** | **45** | **12** | **12** | **12** |

Every program that compiled matched Node in both value encodings. No compiled program crashed, timed out or printed different output at its default scale. One long-running program (long-lodash) was killed at the 4 GB cap at 10x scale.

Matched: date-fns, markdown-it, semver, chalk, minimatch, immer, eventemitter3, pako, mitt (TypeScript source), long-marked, long-lodash, long-async.

## First blockers, ranked

Grouped by the issue that would remove them. "Projects" counts projects whose first blocker is in the row.

| # | First blocker | Projects | Which | Tracking |
| ---: | --- | ---: | --- | --- |
| 1 | Console formatting the compiler cannot classify: `printing a possible built-in Error object` (3), `console formatting of hidden arguments properties` (2), `console.dir` (2) | 7 | marked, acorn, validator; lodash, qs; yaml, long-yaml | #815 |
| 2 | `node:crypto` (3) and the global `crypto` (1) | 4 | uuid, tool-tsc, tool-rollup, nanoid | #739 (sub-issue proposed) |
| 3 | TypeScript sources: extensionless relative imports and `.js` specifiers naming `.ts` files | 4 | ts-neverthrow, ts-pattern, ts-zod3, ts-superstruct | none yet (issue proposed) |
| 4 | `node:string_decoder` (2) and `node:assert` (1) | 3 | iconv-lite, http-express, cli-yargs | #739 (sub-issue proposed) |
| 5 | Compile exceeds 300 s (1.6–1.8 GB) | 2 | rxjs, ramda | #712 (sub-issue proposed) |
| 6 | `node:http` | 2 | http-node, http-fastify | #737 |
| 7 | `node:stream` | 2 | fs-glob (fast-glob), stream-zlib-crypto | #736 |
| 8 | `node:worker_threads` | 2 | threads-primes, tool-eslint | #740 |
| 9 | The global `navigator`, behind `typeof navigator !== "undefined"` (zod) or in a module Node never loads (debug's `browser.js`) | 2 | zod, debug | #709, #708 |
| 10 | The globals `URL` (1) and `atob` (1) | 2 | ajv, js-yaml | #739 |
| 11 | `node:child_process` | 1 | cli-commander | #881 |
| 12 | Import attributes | 1 | tool-babel (@babel/core 8) | #743 |
| 13 | `Intl.ListFormat with an observable Intl lookup` | 1 | tool-prettier | #745 |

By class: 21 projects stop at a missing Node or Web API (rows 2, 4, 6–11, 13 and `console.dir`), 6 at a construct the compiler does not lower (rows 1 and 12 without `console.dir`), 4 at module resolution, 2 at the compile timeout. Node APIs block all 13 tier-3 applications and tools; none of them reached code generation.

The stretch targets all stop within 0.3 s at load-time imports: tsc (`node:crypto`, inside a `try`), Babel (import attributes), Prettier (Intl lookup), ESLint (`node:worker_threads`), Rollup 3 (`node:crypto`), Express (`node:string_decoder` via iconv-lite), Fastify (`node:http`). Their compile time and memory past these points are unmeasured.

### TypeScript sources after `typescript` transpile

| Project | `.ts` build | Transpiled JS build | Transpiled JS run |
| --- | --- | --- | --- |
| ts-mitt | match | ok | match |
| ts-pattern 5.9.2 | resolution | ok | match |
| ts-neverthrow 8.2.0 | resolution | `printing a possible built-in Error object` (#815) | |
| ts-zod3 (zod 3.23.8 src) | resolution | the global `URL` (#739) | |
| ts-superstruct 2.0.2 | resolution | compiler SIGSEGV, no diagnostic (issue proposed) | |

The `.ts` builds stop at the entry module's first import, so TypeScript syntax coverage in the other files is unmeasured. ts-pattern's transpiled JS matches Node, so resolution is its only known blocker.

## Performance versus Node

### Compile cost

| Program | Package sources | Compile wall | Compile peak RSS | Stripped executable |
| --- | ---: | ---: | ---: | ---: |
| ts-mitt | 4 KiB | 3.0 s | 187 MB | 6.1 MB |
| long-async | 1 KiB | 5.9 s | 197 MB | 6.4 MB |
| eventemitter3 | 36 KiB | 8.9 s | 229 MB | 6.9 MB |
| chalk | 21 KiB | 11.3 s | 241 MB | 19.3 MB |
| immer | 301 KiB | 15.8 s | 274 MB | 20.1 MB |
| semver | 88 KiB | 18.8 s | 306 MB | 8.1 MB |
| pako | 398 KiB | 20.4 s | 369 MB | 13.1 MB |
| minimatch | 331 KiB | 24.7 s | 330 MB | 8.9 MB |
| long-marked | 120 KiB | 39.6 s | 567 MB | 44.6 MB |
| date-fns | 8.9 MiB | 45.5 s | 685 MB | 27.3 MB |
| markdown-it | 1.0 MiB | 65.7 s | 861 MB | 16.2 MB |
| long-lodash | 1.3 MiB | 76.4 s | 735 MB | 12.3 MB |
| To first diagnostic: lodash | 1.3 MiB | 50.6 s | 629 MB | |
| To first diagnostic: acorn | 0.5 MiB | 78.0 s | 668 MB | |
| To first diagnostic: validator | 0.7 MiB | 200.9 s | 1,709 MB | |
| rxjs | 2.1 MiB | > 300 s | 1,639 MB at kill | |
| ramda | 1.1 MiB | > 300 s | 1,755 MB at kill | |

"Package sources" counts every `.js`/`.ts` file installed, reachable or not. Compile time is roughly 3 s fixed plus front-end and LLVM work that grows with reachable code. The `jsc` encoding builds took 0.98–1.17x the nanbox time and produced executables within 3% of the nanbox size.

### Executable composition

The smallest executable (ts-mitt) is 6.1 MB stripped: 1.7 MB `.text`, 3.9 MB `.rodata`. Two anonymous constants of 1,960 KiB and 461 KiB appear in all twelve executables. Six of twelve link the ICU data blob `icudt78_dat` although their drivers call no `Intl` API: 10.4 MB in chalk and immer, 13.9 MB in date-fns, 13.7 MB in long-marked, 3.7 MB in markdown-it and pako. long-marked has 38.7 MB of `.rodata` (issue proposed).

### Matched programs

| Program | Node wall | Native wall | Node CPU | Native CPU | Node RSS | Native RSS | jsc wall |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| date-fns | 0.702 s | 0.003 s | 1.068 s | 0.003 s | 396 MB | 11.1 MB | 0.003 s |
| markdown-it | 0.054 s | 0.032 s | 0.062 s | 0.032 s | 60 MB | 16.5 MB | 0.029 s |
| semver | 0.040 s | 0.009 s | 0.044 s | 0.009 s | 51 MB | 8.8 MB | 0.009 s |
| pako | 0.041 s | 0.021 s | 0.053 s | 0.021 s | 59 MB | 9.4 MB | 0.021 s |
| chalk | 0.034 s | 0.003 s | 0.033 s | 0.003 s | 52 MB | 7.2 MB | 0.003 s |
| minimatch | 0.036 s | 0.003 s | 0.039 s | 0.004 s | 51 MB | 8.3 MB | 0.003 s |
| immer | 0.030 s | 0.003 s | 0.032 s | 0.003 s | 49 MB | 7.7 MB | 0.003 s |
| eventemitter3 | 0.024 s | 0.002 s | 0.025 s | 0.002 s | 48 MB | 4.4 MB | 0.002 s |
| ts-mitt | 0.024 s | 0.002 s | 0.024 s | 0.001 s | 47 MB | 3.6 MB | 0.002 s |

These drivers do a few milliseconds of work, so the comparison is dominated by Node's startup and module loading (date-fns loads about 300 modules under Node). Run 47300095800 gave the same values within 5 ms.

### Long-running behaviour (leak signal and steady state)

| Workload | Engine | Wall x1 | Wall x10 | Peak RSS x1 | Peak RSS x10 | RSS x10 / x1 |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| long-marked (1,500 `marked.parse` per unit) | Node | 0.11 s | 0.36 s | 70 MB | 72 MB | 1.03 |
| | native | 0.48 s | 4.90 s | 141 MB | 1,255 MB | 8.92 |
| long-lodash (300 rounds of 1,000-row `groupBy`/`orderBy` per unit) | Node | 0.16 s | 1.04 s | 76 MB | 94 MB | 1.23 |
| | native | 1.15 s | killed at 8.5 s | 527 MB | 4,096 MB (cap) | ≥ 7.77 |
| long-async (20,000 `Promise.all` batches per unit, bounded `Map`) | Node | 0.15 s | 1.03 s | 102 MB | 173 MB | 1.70 |
| | native | 0.29 s | 2.87 s | 11.1 MB | 11.3 MB | 1.02 |
| long-yaml | Node only | 0.22 s | 1.10 s | 81 MB | 102 MB | 1.27 |

Native RSS grows in proportion to work in the two synchronous library loops, which matches the documented gap that collection does not run inside ordinary functions and loops ([gc.md](../docs/gc.md)); the async workload, which returns to the event loop every batch, stays flat. Steady-state throughput is 13.6x lower than Node for marked and 7.2x lower for lodash (at 1x), and 2.8x lower for the async workload (issue proposed).

### HTTP throughput and threads (Node reference only)

No native server or worker program compiled. Node figures on the same runner, with a Node client using 16 keep-alive connections for 5 s, across the three runs: `node:http` 12,233–44,252 requests/s, Express 5 22,107–43,419, Fastify 5 10,857–40,572 (p50 0.3–1.2 ms). The client shares the 4 vCPUs with the server, so these ranges show runner variance rather than framework differences. Node `worker_threads` prime counting: 1.70–1.79x at 2 workers and 1.38–1.87x at 4 workers over 1 worker (0.46 s).

## Largest gaps

- Applications: 0 of 13 tier-3 programs compile; 11 stop at a Node built-in module or global at load time.
- Console: 7 of 45 projects stop at `console.log`/`console.dir` of values the compiler cannot classify (#815).
- Memory over time: 8.9x RSS growth for marked at 10x work (Node 1.03x); lodash exceeds 4 GB at 10x (Node 94 MB).
- Throughput: marked 13.6x, lodash 7.2x, async churn 2.8x slower than Node in steady state.
- Compile: rxjs and ramda exceed 300 s and 1.6 GB; validator takes 201 s and 1.7 GB to reach its first diagnostic.
- Size: 6.1 MB minimum stripped executable; 10.4 MB of ICU data in chalk.
- Robustness: one compiler SIGSEGV (superstruct transpiled JS).

## Console retest (#815)

The seven projects in blocker row 1 were rerun with #1023, #1024 and #1029 merged into one branch (workflow runs [47313684342](https://github.com/Rajaniraiyn/tsllvm/actions/runs/47313684342) and [47317368832](https://github.com/Rajaniraiyn/tsllvm/actions/runs/47317368832)). None stops at console formatting.

| Project | Result | Next blocker |
|---|---|---|
| marked | matches Node | none |
| acorn | matches Node | none |
| qs | matches Node | none |
| validator | matched Node in the first run (264 s compile); timed out at 300 s in the second | compile time near the 300 s limit |
| lodash | compiles; stdout line 5 differs | `_.template` returns `""` (#1032) |
| yaml | stops at compile time | the global `atob` (#739) |
| long-yaml | stops at compile time | the global `atob` (#739) |

## Compared with the previous survey

[05-survey §9](05-survey.md#9-large-real-projects) compiled 18 projects with a release build and a 10-minute limit; only semver and json5 passed as shipped. In this survey, semver, markdown-it, date-fns, chalk, minimatch, immer and pako match Node without shims. The first-ranked blocker then (missing web globals) is still present (`URL`, `atob`, `crypto`, `navigator`), and console formatting is still second. This survey's Babel (@babel/core 8) and TypeScript drivers stop at import attributes and `node:crypto` before front-end cost is visible; the earlier survey's `check` timeouts on @babel/parser and TypeScript were not retested.

## Not measured

- Native HTTP throughput and latency, native thread scaling and native stream/zlib/crypto throughput: no program using `node:http`, `node:worker_threads` or `node:stream` compiles.
- Compile time and memory of the stretch targets past their first diagnostic.
- Second and later blockers: the compiler reports one diagnostic per build.
- Variance: one runner type, three runs for matched programs, one for scaled and server runs. HTTP numbers varied up to 3.6x between runs.
- Apple Silicon and other targets.

## Reproduce

Label a pull request `ci:survey`, or run the `Project survey` workflow by hand once it is on main (`gh workflow run project-survey.yml -f projects="lodash rxjs"`). Artifacts: `project-survey` (merged JSON and Markdown) and `project-survey-shard-N`. Locally, `node scripts/project-survey.ts --stage DIR --project ID` fetches and stages a project without building it.
