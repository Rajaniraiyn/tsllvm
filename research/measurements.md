# Architecture measurements

## Conformance

The full Test262 reports below count execution variants, including strict
and sloppy runs. They use Test262 revision `4e4505c343d64b3c25da2338f2594504b0728594`.
The run at `ea13729` predates the async completion harness change in
[#103](https://github.com/Rajaniraiyn/tsllvm/pull/103).

| Full run | Pass | Fail | Compile unsupported | Crash | Timeout | Total |
|---|---:|---:|---:|---:|---:|---:|
| Initial published ratchet at `8221d90` [#43](https://github.com/Rajaniraiyn/tsllvm/pull/43) | 38,155 | 13,713 | 42,828 | 1 | 6 | 94,703 |
| Main at `ea13729`, sum of all 32 `-O2` artifacts [run 46436948259](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46436948259) | 57,798 | 15,231 | 21,656 | 1 | 17 | 94,703 |
| Main at `5f340279` [run 46479523138](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46479523138) | 70,309 | 3,584 | 20,795 | 1 | 14 | 94,703 |
| Main at `c9fb2023` [run 46496451622](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46496451622) | 71,055 | 3,386 | 20,249 | 1 | 12 | 94,703 |

| Main at `b35c873`, sum of all 32 `-O2` artifacts [run 46645806549](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46645806549) | 73,857 | 2,677 | 18,153 | 1 | 15 | 94,703 |

Main at `b75d028f` requires 70,309 variants in
[`conformance/test262-exec.txt`](../conformance/test262-exec.txt). The
later full run measured 748 gains and two losses relative to that baseline.
The two losses were Date offset stress timeouts. The native Date offset
cache cleared the eight wide shards on its branch. A full run is needed to
measure the updated all-suite total.
[Baseline update](https://github.com/Rajaniraiyn/tsllvm/pull/362),
[Full-run gap review](https://github.com/Rajaniraiyn/tsllvm/pull/398),
[Date offset cache](https://github.com/Rajaniraiyn/tsllvm/pull/387)

The Intl-specific CI job at `4f7c21a5` ran the fixed one-quarter
`intl402/` sample at `-O2` with the pinned provider. It recorded 185 passes
(180 gains over the five expected passes), 17 failures and 1,473 compile
unsupported variants across 1,675 variants, with zero crashes or timeouts.
The largest unsupported bucket was Temporal (1,061 variants).
[Planner change](https://github.com/Rajaniraiyn/tsllvm/pull/399),
[Intl shard](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46564433290/job/142361284684)

The ratchet counts the variants checked into the repository and grows
through verified proposals.
The PR sample covers a fixed 1/16 of the suite over eight partitions, with
a deterministic optimized subset and all sampled expected passes at `-O2`.
[#43](https://github.com/Rajaniraiyn/tsllvm/pull/43),
[#102](https://github.com/Rajaniraiyn/tsllvm/pull/102),
[#104](https://github.com/Rajaniraiyn/tsllvm/pull/104)

Compatibility CI at `ad6fb78` measured 5 passes and 6 compile-unsupported
programs across 11 corpus programs, with both checked-in corpus entries
passing. The first blockers were `process.argv` (2), assignment to an
undeclared variable (1), `node:events` (1), `node:fs` (1), and a dynamic
RegExp constructor pattern (1).
[Corpus artifact](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46440968330#artifacts)

The expanded corpus on the open corpus stack recorded 9 passes out of 19
programs, with zero output mismatches, crashes, timeouts or baseline
regressions. That run includes workloads absent from the 11-program main
snapshot, so the two pass counts cover different inputs.
[#175](https://github.com/Rajaniraiyn/tsllvm/pull/175),
[native CI report](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46447905234)

Main at `999a627` passed 7 of 14 corpus programs, including the two new
checked-in fixtures and Octane DeltaBlue. No program mismatched Node, crashed,
timed out, or regressed against the corpus baseline. The seven compile
blockers were `node:events` (2), `process.argv` (2), `node:fs` (1), the
global `module` (1), and assignment to an undeclared variable (1).
[Post-merge corpus report](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46458129413#artifacts)

Compatibility CI at `4f7c21a5` passed all 12 checked-in corpus workloads
out of 21 total. Eight were compile unsupported and Lodash timed out in
compilation. The compile blockers were `process.argv` (2), `node:events`
(2), assignment to an undeclared variable (2), `node:fs` (1) and the
global `Buffer` (1).
[Compatibility job](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46564433290/job/142361284474)

## Executable size

Unstripped Linux files in bytes from compatibility CI. Native entry and
capability pruning landed in #78. Named realm and prototype-family
pruning landed in #88.
[#62](https://github.com/Rajaniraiyn/tsllvm/pull/62),
[#78](https://github.com/Rajaniraiyn/tsllvm/pull/78),
[#88](https://github.com/Rajaniraiyn/tsllvm/pull/88)

| Workload | Size gate baseline | Capability pruning | Realm and family pruning |
| --- | ---: | ---: | ---: |
| Literal hello world | 16,032 | 16,032 | 16,032 |
| Dynamic console | 530,960 | 61,984 | 57,512 |
| Wrapped console | | | 370,024 |
| Hinted subtraction, NaN-box | 513,912 | 48,936 | 44,344 |
| Hinted subtraction, JSC | 497,416 | 48,936 | 44,384 |
| BigInt, NaN-box | 526,504 | 70,112 | 65,680 |
| BigInt, JSC | 510,000 | 70,152 | 61,696 |
| Euclid corpus program | 518,576 | 49,472 | 49,016 |

The wrapped console benchmark entered compatibility CI in #88. The PR
separately reports 612,144 bytes from before named realm pruning.

After the RegExp and FFI merges, main at `999a627` passed all executable
size limits. Wrapped console measured 396,960 bytes against its 425,984-byte
limit. BigInt measured 65,712 bytes for NaN-box and 61,696 for JSC. The
benchmark artifact from `a7e1a51`, before the FFI merges, reports those same
BigInt sizes. The runs used different CPU models.
[Before FFI](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46455567740#artifacts),
[post-merge CI](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46458129413)

After the realm stack, compatibility CI at `fc62bb31` measured 86,952 bytes
for dynamic console and 456,688 bytes for wrapped console. The limits are
73,728 and 425,984 bytes, respectively. Hinted subtraction exceeded its
limit by 24 bytes in both encodings. BigInt exceeded its limit by 864 bytes
for NaN-box and 912 bytes for JSC. Euclid exceeded its limit by 568 bytes.
The realm reachability patch reports focused console probes of 57,920 and
410,248 bytes with the original limits. Main CI must still confirm recovery
for the remaining probes.
[Main CI](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46469411968),
[realm reachability](https://github.com/Rajaniraiyn/tsllvm/pull/274)

After standalone RegExp and the release driver landed, compatibility CI on
the combined tree at `001d173b` measured 5,534,640 bytes for dynamic console
and 10,857,280 bytes for wrapped console. The linked RegExp compiler can be
retained by generic dispatch even in these closed programs. The reachability
fix reports demand to the driver so it supplies the archive only when needed.
[Combined CI](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46479778267/job/142068264906),
[RegExp reachability](https://github.com/Rajaniraiyn/tsllvm/pull/253)

Compatibility CI at `4f7c21a5` confirmed that all eight size probes
were within their gates after the realm and standalone RegExp pruning
changes. These are unstripped Linux `-O2` executables.
[Realm pruning](https://github.com/Rajaniraiyn/tsllvm/pull/274),
[RegExp pruning](https://github.com/Rajaniraiyn/tsllvm/pull/253),
[Compatibility job](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46564433290/job/142361284474)

| Workload | Bytes | Gate (bytes) |
| --- | ---: | ---: |
| Literal hello world | 16,032 | 18,432 |
| Dynamic console | 63,776 | 73,728 |
| Wrapped console | 381,712 | 425,984 |
| Hinted subtraction, NaN-box / JSC | 46,360 / 46,216 | 61,440 each |
| BigInt, NaN-box / JSC | 71,664 / 63,400 | 81,920 each |
| Euclid corpus program | 55,288 | 61,440 |

## Runtime and CI throughput

- The shared append buffer moved the String builder benchmark from
  76.83 to 3.57 ms for NaN-box and 76.98 to 3.09 ms for JSC. The short-string
  concat control was 7.0% slower for NaN-box and 5.4% faster for JSC. The
  runs used matching CPU models, 11 fresh processes per mode and the same
  Node oracle. [#44](https://github.com/Rajaniraiyn/tsllvm/pull/44)
- The checked int32 loop with late overflow fell from 110 to 38 x86-64
  instructions in the optimized NaN-box `main` and from 144 to 37 in JSC.
  The elapsed samples also fell, with 17.87 to 2.62 ms in NaN-box and
  17.55 to 2.24 ms in JSC. Baseline and candidate ran on different CPU
  models, so the instruction counts give the cleaner comparison.
  [#91](https://github.com/Rajaniraiyn/tsllvm/pull/91)
- The immutable own-data snapshot cut repeated frozen reads from 11.66
  to 5.06 ms for NaN-box and 11.79 to 5.31 ms for JSC. The sealed
  mutation control stayed near 46 ms. These are same-run on/off medians
  from 11 fresh `-O2` processes per mode, including startup and checked
  against Node. [#98](https://github.com/Rajaniraiyn/tsllvm/pull/98)
- The precompiled runtime with selective inlining reduced the median PR
  Test262 partition from 171.2 to 13.9 seconds in a paired 1,451-variant
  run. All eight reports matched after timing fields were removed.
  [#75](https://github.com/Rajaniraiyn/tsllvm/pull/75)
- The full pinned-suite workflow after runtime reuse and sparse-index
  formatting took 32 minutes 15 seconds on the merged throughput tree.
  The initial completed run took 3 hours 7 minutes 9 seconds. Summed
  partition execution fell from 19 hours 47 minutes 58 seconds to 1 hour
  49 minutes. This comparison spans compiler revisions.
  [#87](https://github.com/Rajaniraiyn/tsllvm/pull/87),
  [merged run 46430246562](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46430246562)

- In the compatibility smoke at `4f7c21a5`, BigInt took 5.10 ms
  (NaN-box), 4.65 ms (JSC) and 28.19 ms (Node). Hinted subtraction
  took 7.04 ms, 8.17 ms and 25.02 ms in the same modes, with hints off
  for the native timings. With hints on, the medians were 7.45 ms and
  8.32 ms. All figures include startup and are medians of seven fresh
  processes per mode on one x86-64 Linux host. For the TypeScript workload,
  both Node modes time the same generated JavaScript.
  [Benchmark harness](https://github.com/Rajaniraiyn/tsllvm/pull/350),
  [Compatibility job](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46564433290/job/142361284474)
- The direct RegExp emitter measured 1,058,240 stripped bytes and
  17.8 µs per warm cache miss. The LLVM-only LLJIT probe measured
  31,185,856 bytes and 4.21 ms. Once compiled, matching took 281 ns
  per input in the direct build and 223 ns in the LLVM build. Both
  probes used the same graph, helper ABI and Linux runner.
  [Emitter comparison](https://github.com/Rajaniraiyn/tsllvm/pull/243),
  [CI measurement](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46468561275/job/142024685130)

The Benchmarks workflow at `da8cb09b` measured the following on one
Linux x64 AMD EPYC 7763 runner. Run times are startup-inclusive medians
of 11 fresh processes per mode at native `-O2` and Node v26.13.1.
Sizes are the reported native executable bytes. These are same-run
comparisons with Node.
[Benchmarks artifact](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46599676197)

| Workload | NaN-box (ms) | JSC (ms) | Node (ms) | NaN-box bytes | JSC bytes |
| --- | ---: | ---: | ---: | ---: | ---: |
| hot-completion | 9.89 | 10.93 | 29.97 | 372,432 | 364,216 |
| json | 24.58 | 23.97 | 42.09 | 11,115,296 | 11,103,080 |
| regexp-native | 45.70 | 44.46 | 38.32 | 393,168 | 385,072 |
| string-builder | 3.45 | 3.28 | 30.99 | 380,432 | 368,240 |
| string-concat | 22.05 | 22.71 | 39.01 | 46,440 | 46,296 |

## Main at `a370d447` (2026-12-01)

Measured on main and on a packaged release build of `a370d447`.

| Measure | Result |
|---|---|
| Test262 at `b35c873`, by directory | language 34,429/36,421 (94.5%); built-ins 35,004/47,097 (74.3%); annexB 1,204/1,365 (88.2%); intl402 705/6,810 (10.4%) |
| Largest unsupported buckets | `Temporal` 13,466; dynamic `import()` without an on-disk entry 1,135; `Atomics` 782; `with` 337; observable Intl lookups (NumberFormat, DateTimeFormat, Locale) 769 |
| Corpus (main CI at `a370d44`) | 27 pass, 0 fail, 2 compile-unsupported (`commander-variadic`: `node:child_process`; `json5-cli`: `process.stdin`), 1 timeout (`lodash-orders`) |
| Fuzz sweep at `ffe4975` | 1,024 Node comparisons, both encodings, 0 divergences |
| Executable size, Linux `-O2` unstripped | hello world 16,072 B; dynamic console 63,600; BigInt 63,472–71,736; Euclid 51,048; wrapped console 395,536; private-field loop 386,008 |

The packaged release build against Node 26.12 on one machine is in [survey §1](05-survey.md#1-measured-state-of-the-release-binary):
- startup 0.71 ms against 24.6 ms
- hello-world RSS 1.9 MB against 51.8 MB
- 5–14× slower on long object-heavy programs (Richards, DeltaBlue, Splay, n-body)
- more RSS where garbage is allocated outside collection points

The profiled causes and fixes are [roadmap phase 1](../docs/design/roadmap.md#phase-1-throughput-and-memory-the-measured-gaps).

## Deployment-unit LLVM pipelines

The [#726 benchmark job](https://github.com/Rajaniraiyn/tsllvm/actions/runs/47134899332/job/144357168683)
compared three existing benchmark workloads with LLVM 23.1.4, NaN-box
values and `-O2` on one Linux x86-64 runner. Runtime is the median of
11 fresh processes, including startup. Each process matched Node. Build
wall time is a single sample. Peak RSS is the largest peak across the
sequential build stages and text bytes are the ELF `.text` size. The
startup check also verified the absence of unused decimal and RegExp
provider definitions in every mode.

`Default` links runtime bitcode and uses tsllvm's current per-module
optimizer. `Precompiled` uses the existing small runtime importer.
Literal specialization and outlining vary the production pipeline.
The external variants start from the same already linked `-O0` bitcode.
ThinLTO adds a synthetic two-way split and summary-based import, which
exercises LLVM's importer and leaves package boundaries and incremental
reuse for a separate experiment. The instrumented build trains on
one execution of each measured input. Reproduce with
`mise run --skip-deps bench:lto` after building the compiler.

Each table cell gives **build ms / peak MiB / runtime ms / text bytes**.

| Pipeline | Startup | Array | Closure |
| --- | ---: | ---: | ---: |
| default | 282 / 171.1 / 1.44 / 331 | 2324 / 182.8 / 7.60 / 1,686,434 | 2416 / 183.7 / 5.57 / 1,700,034 |
| precompiled | 105 / 136.1 / 1.57 / 701,442 | 163 / 140.5 / 10.50 / 1,135,394 | 165 / 142.1 / 6.51 / 1,132,722 |
| literal-specialization | 267 / 171.6 / 1.43 / 331 | 2304 / 183.0 / 7.67 / 1,686,434 | 2430 / 183.6 / 5.61 / 1,700,034 |
| outlining | 278 / 171.6 / 1.44 / 331 | 2392 / 182.9 / 7.49 / 1,689,010 | 2490 / 183.8 / 5.62 / 1,702,722 |
| linked-default | 302 / 159.1 / 1.46 / 331 | 2515 / 163.5 / 7.60 / 1,686,434 | 2588 / 165.1 / 5.65 / 1,700,034 |
| full-post-link | 297 / 159.1 / 1.47 / 331 | 2253 / 163.5 / 7.59 / 1,703,778 | 2288 / 165.1 / 5.52 / 1,717,378 |
| full-pre-post-link | 309 / 159.1 / 1.46 / 331 | 3214 / 163.5 / 7.64 / 1,703,714 | 3289 / 165.1 / 5.61 / 1,715,762 |
| thin-import | 333 / 159.1 / 1.45 / 553 | 2732 / 163.5 / 8.67 / 1,726,242 | 2872 / 165.1 / 5.63 / 1,764,498 |
| instrumentation-pgo | 299 / 159.1 / 1.47 / 316 | 2692 / 163.5 / 7.18 / 1,684,802 | 2626 / 165.1 / 5.58 / 1,691,506 |

Keep the current whole-bitcode default. Post-link LTO alone had similar
runtime, with about 17 KiB more text in each CPU workload. Adding the
pre-link passes increased CPU-workload build times with no corresponding
runtime gain. Literal specialization preserved text size and had nearly
identical runtime. Outlining added text on the two CPU workloads and
had little effect on runtime.

Keep the existing precompiled importer for inexpensive builds. It
cut the array and closure builds from over two seconds to about 165 ms,
while adding runtime cost. The synthetic ThinLTO pipeline reduced the
peak build-stage RSS relative to the production build on those workloads.
It took longer to build, increased text size, and slowed the array workload
from 7.60 to 8.67 ms. Test ThinLTO with reusable package partitions before
considering an importer replacement.

Instrumentation PGO reduced the array workload from 7.60 to 7.18 ms
against the unprofiled pipeline on the same bitcode. It made little
runtime difference on startup and closure. Training added 3.45 seconds
of build and merge time for the array case and 3.56 seconds for closure.
Defer a shipped profile until a separate training corpus shows an
improvement on held-out inputs. The runner's hardware-cycle probe failed
without a diagnostic and LLVM BOLT was unavailable, so there is no
sample-profile or post-link layout measurement from this run.

## Immutable module-init string image

The [#728 benchmark job](https://github.com/Rajaniraiyn/tsllvm/actions/runs/47163485123/job/144467125627)
compared ordinary module evaluation with an opt-in image at `e7134af44`.
Both builds used the same compiler on one Ubuntu 24.04 runner. The
benchmark imported a shared string prefix across a three-module ESM graph
and printed either 4 or 128 derived labels. Startup includes process
launch and output. Each mode used 31 alternating fresh launches with warm
file caches. All stdout matched Node. Build time and peak compiler RSS
are medians of three builds. Fault counts are medians from a second set
of alternating launches.

| Labels | Mode | Build (ms) | Peak RSS (KiB) | Startup median (ms) | Startup min–max (ms) | Minor faults | Major faults | ELF relocations | Linked bytes |
| ---: | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 4 | ordinary | 2471.37 | 187256 | 2.507 | 2.388–2.899 | 158 | 0 | 3987 | 6875080 |
| 4 | image | 2444.79 | 186912 | 2.491 | 2.393–2.649 | 158 | 0 | 3991 | 6866528 |
| 128 | ordinary | 2899.41 | 190976 | 2.473 | 2.397–3.541 | 176 | 0 | 3987 | 6935112 |
| 128 | image | 2544.31 | 189076 | 2.432 | 2.377–2.994 | 166 | 0 | 4115 | 6910144 |

The pilot folded bounded ASCII string initializers across acyclic static
ESM imports. Each image string had immutable UTF-16 units and a static
string header with a loader relocation for the units pointer. The original
binding store published the boxed string at runtime, preserving evaluation
order and temporal dead zones. A frontend probe checked that the image
appeared only with the flag enabled and disappeared when a dependency
became mutable and effectful or introduced an import cycle.

Drop this pilot. The startup medians differed by at most 0.041 ms and the
sample ranges overlapped. With 128 labels, the image added 128 relocations
and reduced build time by 12%, linked size by about 24 KiB, and minor faults
by 10 in this synthetic workload. Revisit static images when profiles show
measurable module-init cost in representative applications. A reusable
package summary would need to fingerprint the resolved imports and the
purity and value proofs consumed by the fold, along with the compiler,
target, value encoding and runtime ABI. The pilot proved eligibility from
source on each build.

## Large-package front-end probe

`mise run profile:frontend` stages the pinned npm inputs without changes. The
table records a bounded 8-second Linux probe for each input. The main tool was
the compiler from [CI run 47102357268](https://github.com/Rajaniraiyn/tsllvm/actions/runs/47102357268).
The candidate was the packaged compiler from [PR CI run 47111442366](https://github.com/Rajaniraiyn/tsllvm/actions/runs/47111442366).

| Input | Main result | Candidate result |
| --- | --- | --- |
| @babel/parser 7.28.5, 512,279 bytes | timed out at 8.00 s, 589,436 KiB peak RSS | lowered to dyn MLIR in 0.14 s, 141,324 KiB peak RSS |
| TypeScript 5.9.3 CLI, 6,213,092 bytes | `node:crypto` diagnostic at 0.13 s, 128,768 KiB peak RSS | same diagnostic at 0.08 s, 131,036 KiB peak RSS |

A stack sample of the main Babel probe reached `ErrorFlow::validate`. The
candidate found no source for a checked observation and skipped the fixpoint
after 56,990 initial flow edges. A consumer that calls the pinned Babel parser
also reached dyn MLIR in 0.12 s. Its native build exceeded the 8-second probe
budget, so native output remains unverified. The TypeScript diagnostic arrives
before the fixpoint, so the profile has no ErrorFlow counters for that input. The
`node:crypto` work is tracked in [#739](https://github.com/Rajaniraiyn/tsllvm/issues/739).
