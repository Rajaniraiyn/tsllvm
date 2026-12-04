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

## TypeScript gate and guard miss counter

[#962](https://github.com/Rajaniraiyn/tsllvm/issues/962) added the
principle 6 gate to the bench job. Each typed workload is built from its
erased JavaScript, from its annotations (`TSLLVM_HINTS=on`, or `ast` for
annotated-arithmetic) and with lying hints (`TSLLVM_HINTS=lie`), in both
value encodings, with 11 fresh processes per mode. The bounds are:

- annotated median at most max(2%, erased p95-to-median spread) slower than
  erased
- lying-hint median, and annotated median under forced misses, at most 6%
  slower. This initial bound comes from #872's forced-miss measurements of
  2.3% (NaN-box) and 5.3% (JSC). Tighten it as more workloads report.
- annotated executable at most 1% larger
- every build's output equal to Node's

**The first gate run found a violation.** On the compiler at `5a06131ea`
([bench run](https://github.com/Rajaniraiyn/tsllvm/actions/runs/47238744899)),
annotated Richards was 8.4% (NaN-box) and 9.5% (JSC) slower than erased,
and annotated DeltaBlue 3.7% and 5.1% slower. Richards has no Number guard
sites. Seven cold slot-hinted reads in `runRichards` linked
`tsllvm_rt_object_get_hinted` next to `tsllvm_rt_object_get_literal`. The two
entries shared the `static inline` helper `get_literal`, and LTO stopped
cloning it into the generic entry. All 157 generic literal reads then called
one copy that kept the hinted branch and an unfolded prediction argument
(`--emit=llvm-ir`, hints off against `ast`). Marking `get_literal` always
inline restores the generic entry the erased build uses. The gate's PR
includes this fix.

Gate results with the fix, Intel Xeon 6975P-C runner
([run](https://github.com/Rajaniraiyn/tsllvm/actions/runs/47241962336/job/144741397320)).
Medians in ms, change against erased:

| Workload | Encoding | Erased | Annotated | Lying hints | Annotated size |
| --- | --- | ---: | ---: | ---: | ---: |
| annotated-arithmetic | nanbox | 16.04 | 11.73 (−26.8%) | 11.55 (−28.0%) | +0.0% |
| annotated-arithmetic | jsc | 18.86 | 11.46 (−39.3%) | 11.38 (−39.7%) | +0.0% |
| annotated-arithmetic, forced miss | nanbox | 36.74 | 37.22 (+1.3%) | 37.03 (+0.8%) | |
| annotated-arithmetic, forced miss | jsc | 39.23 | 40.04 (+2.1%) | 40.14 (+2.3%) | |
| class-layout | nanbox | 22.50 | 22.23 (−1.2%) | 21.82 (−3.0%) | +0.0% |
| class-layout | jsc | 21.01 | 21.25 (+1.1%) | 20.67 (−1.6%) | +0.0% |
| Octane Richards ×100 | nanbox | 305.97 | 310.05 (+1.3%) | 307.00 (+0.3%) | +0.0% |
| Octane Richards ×100 | jsc | 298.89 | 300.89 (+0.7%) | 300.99 (+0.7%) | +0.1% |
| Octane DeltaBlue ×100 | nanbox | 565.75 | 574.07 (+1.5%) | 569.90 (+0.7%) | +0.1% |
| Octane DeltaBlue ×100 | jsc | 544.68 | 544.92 (+0.0%) | 547.89 (+0.6%) | +0.1% |

A slower AMD EPYC 7763 runner
([run](https://github.com/Rajaniraiyn/tsllvm/actions/runs/47240886220/job/144734188076))
measured the same builds with annotated NaN-box Richards +3.8% (bound 3.5%)
and DeltaBlue +3.2% (bound 2.0%), and both JSC rows within bounds. Annotated
NaN-box Octane is slower than erased on both runners. The lying-hint builds
are not, so the cause is a residual cost of correct annotations, not of
guards. It sits at the bound and can make the gate fail on some runners until
it is found.

The deliberately slowed check built every hinted program at `-O0`
([run](https://github.com/Rajaniraiyn/tsllvm/actions/runs/47240832942/job/144734109863)).
The gate failed on every workload, with annotated 10–90% slower than erased.

**Paired gate ([#1010](https://github.com/Rajaniraiyn/tsllvm/issues/1010)).**
The median-over-median gate above failed on runner noise: unrelated PRs at
+2.2% to +2.6% against the 2% bound, and main at `501b7ec7a` with
annotated-arithmetic under forced misses at +9.3% (JSC) against 6%. Those two
binaries had equal sizes but are not byte-identical: the annotated one runs a
guard and misses. The gate now runs erased, annotated and lying-hint builds in
30 alternating rounds on one runner and fails a timing row only when the
bootstrap 95% interval on the median per-round ratio lies entirely beyond the
bound. Byte-identical builds (compared by SHA-256) are not timed. The p95
spread allowance is gone: the interval carries the noise.

**Twenty independent runs.** A Benchmarks dispatch ran the typed workloads
on 20 fresh runners from one compiler build
([run](https://github.com/Rajaniraiyn/tsllvm/actions/runs/47308356620)): 10
Intel Xeon 6975P-C/6973P-C, 4 AMD EPYC 7763, 5 EPYC 9V74 and 1 EPYC 9V45. No
row failed on noise: every Intel run passed, and the same row reproduced within
about 0.5% across Intel runners. Eight AMD runs failed, all on real costs:

| Row (annotated vs erased) | Intel (10 runs) | EPYC 7763 (4) | EPYC 9V74 (5) | EPYC 9V45 (1) |
| --- | ---: | ---: | ---: | ---: |
| Octane Richards, NaN-box | +1.7% to +2.2% | +2.1% to +3.4% | +3.4% to +4.1% | +2.4% |
| class-layout, NaN-box | −3.4% to −2.0% | +1.2% to +3.1% | −2.0% to −1.3% | −1.8% |
| annotated-arithmetic forced miss, JSC (6% bound) | +4.1% to +4.7% | −0.2% to +1.3% | +4.9% to +5.1% | +4.1% |

Richards NaN-box failed in 8 of the 10 AMD runs with intervals such as
+4.1% [+3.9%, +4.5%]; its lying-hint build stays within +0.8% everywhere. It is
the open AMD result from the first gate run: a residual cost of correct slot
hints, larger on AMD, not runner noise. The gate now judges that one row
against 5% as a tracked cost until the cause is fixed. class-layout NaN-box
failed once (+3.1% [+2.7%, +4.2%]) on an EPYC 7763: on that model the same
binary pair measured +1.2% to +3.1% across four runners, a spread between
machines that one run's interval cannot see. The forced-miss JSC row holds
+4% to +5% against the 6% bound on Intel and EPYC 9V74.

**Guard miss counter: dropped.** The prototype (`043270063` on branch
`w/gate/962-miss-counter`, flag `-Xllvm -tsllvm-guard-miss-limit=N`) gave
each Number guard (`dyn.number_pair` branch) a private i8 counter. The hit
path loaded it and required `count < N`. A new block on the miss edge
incremented it, saturating at N. After N misses the site always took the
generic path. With N = 4, on the EPYC runner above, against the same builds
without the counter (NaN-box / JSC):

| Workload | Guard sites | Annotated + counter | Lying hints + counter |
| --- | ---: | ---: | ---: |
| annotated-arithmetic, numeric | 2 | −2.6% / +1.2% | +0.5% / +2.8% |
| annotated-arithmetic, forced miss | 2 | −1.9% / −1.7% | −1.5% / −1.4% |
| class-layout | 0 | −0.7% / +0.7% | +0.2% / +0.3% |
| Octane Richards | 0 | −0.3% / −0.8% | +0.6% / +0.1% |
| Octane DeltaBlue | 1 | +0.4% / −0.2% | +0.3% / +0.5% |

An earlier run on the uncorrected runtime
([run](https://github.com/Rajaniraiyn/tsllvm/actions/runs/47238744899))
showed −6.0% for class-layout with the counter. It has no guard sites, so
the two binaries were identical, and that difference is the noise floor.

The hit-path cost is within noise, as the issue required, but the counter
gains nothing. A miss already continues in the code the erased program runs,
so a saturated site saves only the tag test, below the 1–2% run-to-run
noise. The typed workloads have at most two guard sites, so a per-site
global adds data and code to measure nothing. The prototype is not merged.
The 6% lying-hint bound carries the guarantee instead. Revisit the counter if
a guard family ever has a miss path slower than the erased code, for
example a deoptimizing or cloned loop guard.

## Specialization census

[#1054](https://github.com/Rajaniraiyn/tsllvm/issues/1054) asks what LLVM already does to the program's runtime calls before a general specializer is designed. `--print specialization` answers that (`crates/tsllvm-backend/cpp/SpecializationCensus.cpp`):

- Before the runtime is linked, it numbers every call in the lowered program.
- During the O2 pipeline, it collects optimization remarks.
- After optimization, it classifies each site:
  - **inlined**: no copy survives, and the callee was inlined;
  - **removed**: no copy survives and the callee was never inlined, so the call was folded or was dead;
  - **cold**: every surviving copy sits behind an edge taken less than 1% of the time, which means a guard miss or an exception path;
  - **general**: anything else, with the blocker: indirect, no body, `noinline`, or the inliner's own reason.

Dead-argument elimination and argument promotion rebuild every call to a function whose signature they change. The rebuilt call loses the site tag but keeps the callee's name, so it is counted against an untagged site of the same callee. A call that survives is never reported as inlined or removed.

`scripts/specialization-census.ts` compiles, without running, every `bench/` workload, the real-world corpus and the project survey. The bespoke paths these numbers are set against are in the [inventory](specialization-inventory.md).

Run: main `05d3c37bf` plus the count of rebuilt calls, [run 47356758681](https://github.com/Rajaniraiyn/tsllvm/actions/runs/47356758681), GitHub-hosted ubuntu-24.04, NaN-box, -O2. Survey projects that stop at a compile-time diagnostic (the known blockers in [project-survey.md](project-survey.md)) report nothing.

| Set | Compiled | Sites | Inlined | Removed | Cold path | General |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| bench | 40/40 | 6088 | 5133 (84.3%) | 83 (1.4%) | 10 (0.2%) | 862 (14.2%) |
| corpus | 28/30 | 57614 | 50726 (88.0%) | 484 (0.8%) | 104 (0.2%) | 6300 (10.9%) |
| survey | 18/45 | 438224 | 372880 (85.1%) | 6853 (1.6%) | 1783 (0.4%) | 56708 (12.9%) |
| all | 86/115 | 501926 | 428739 (85.4%) | 7420 (1.5%) | 1897 (0.4%) | 63870 (12.7%) |

| Blocker | Sites | Share |
| --- | ---: | ---: |
| inliner: TooCostly | 56970 | 89.2% |
| noinline | 6215 | 9.7% |
| noinline (cold) | 685 | 1.1% |

The `TooCostly` share covers two cases:

- **Large callees.** These are inline caches and generic lookups: `object_get_literal` (77 instructions), `object_get` (144), `construct`, `array_method` and `regexp_push`.
- **Small callees in callers that have used their budget.** `tsllvm_rt_truthy` (23 instructions) and `stack_leave` (27) are general at 5,360 and 4,646 sites. Nearly all of these are in large module-scope functions of survey bundles.

All `noinline` sites are the stack guard. Indirect calls and bodyless declarations are not a blocker class at the call sites the program makes: they appear only after inlining (below).

Entry points by sites (top 16):

| Entry point | Programs | Sites | Inlined | Removed | Cold | General | Size | Memory | Main blocker |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- | --- |
| `tsllvm_rt_truthy` | 52 | 58114 | 52597 | 0 | 157 | 5360 | 23 | read | inliner: TooCostly (5360) |
| `tsllvm_rt_string_lit` | 70 | 55132 | 55132 | 0 | 0 | 0 | 10 | – | – |
| `tsllvm_rt_stack_leave` | 39 | 49822 | 44895 | 0 | 281 | 4646 | 27 | any | inliner: TooCostly (4646) |
| `tsllvm_rt_binary_sne` | 34 | 39013 | 39013 | 0 | 0 | 0 | 3 | – | – |
| `tsllvm_rt_stack_enter_with_receiver` | 31 | 37972 | 37972 | 0 | 0 | 0 | 32 | – | – |
| `tsllvm_rt_object_get_literal` | 63 | 28405 | 99 | 29 | 23 | 28254 | 77 | any | inliner: TooCostly (28254) |
| `tsllvm_rt_regexp_get` | 18 | 18163 | 18163 | 0 | 0 | 0 | 5 | read | – |
| `tsllvm_rt_check_init` | 73 | 17880 | 17880 | 0 | 0 | 0 | 6 | – | – |
| `tsllvm_rt_invoke_inline` | 65 | 12710 | 12710 | 0 | 0 | 0 | 13 | – | – |
| `tsllvm_rt_regexp_character` | 19 | 12615 | 12615 | 0 | 0 | 0 | 32 | any | – |
| `tsllvm_rt_stack_enter` | 39 | 11850 | 11850 | 0 | 0 | 0 | 30 | – | – |
| `tsllvm_rt_regexp_set` | 18 | 10918 | 10918 | 0 | 0 | 0 | 5 | any | – |
| `tsllvm_rt_object_define` | 44 | 9788 | 9740 | 0 | 0 | 48 | 13 | any | inliner: TooCostly (48) |
| `tsllvm_rt_capture_set_ref` | 34 | 9565 | 9565 | 0 | 0 | 0 | 15 | – | – |
| `tsllvm_rt_capture_ref` | 34 | 9564 | 9564 | 0 | 0 | 0 | 15 | – | – |
| `tsllvm_rt_object_set_literal` | 44 | 7337 | 4473 | 59 | 3 | 2802 | 74 | any | inliner: TooCostly (2802) |

Calls that inlined runtime bodies leave in program code on hot paths (top 10):

| Callee | Calls | Memory |
| --- | ---: | --- |
| `str_from_wtf8` | 52596 | any |
| `(indirect)` | 12330 | – |
| `define_own_or_throw` | 9360 | any |
| `init_intrinsics` | 7967 | any |
| `getenv` | 6225 | read |
| `element_define` | 6191 | any |
| `range_error` | 4175 | any |
| `strict_eq` | 3987 | read |
| `tsllvm_rt_realm_global` | 3456 | any |
| `rx_character_class` | 3192 | any |

These are what stop LLVM after inlining:

- `str_from_wtf8` is the lazy materialization inside `tsllvm_rt_string_lit`.
- `init_intrinsics` and `tsllvm_rt_realm_global` are lazy realm initialization on the lookup path.
- `(indirect)` is calls through `fn->code`.
- `getenv` is the string-buffer switch on `str_concat`.

Almost all of them have inferred memory effects `any`. So LICM and GVN cannot move loads across them:

Optimization remarks in program functions, all sets:

| Pass | Applied | Missed | Analysis |
| --- | ---: | ---: | ---: |
| gvn | 33965 | 2682742 | 0 |
| inline | 468324 | 455009 | 0 |
| licm | 65484 | 251703 | 0 |
| slp-vectorizer | 74 | 162896 | 0 |
| dfa-jump-threading | 2 | 39091 | 11863 |
| inline-cost | 0 | 11133 | 0 |
| TTI | 7718 | 0 | 0 |
| loop-vectorize | 1 | 4399 | 55109 |
| loop-interchange | 0 | 3336 | 0 |
| deadargelim | 850 | 0 | 0 |
| loop-unroll | 814 | 0 | 0 |
| tailcallelim | 71 | 0 | 0 |
| loop-delete | 1 | 0 | 0 |

Loop vectorizer reasons (top 8):

| Reason | Count |
| --- | ---: |
| CantVectorizeLibcall: loop not vectorized: call instruction cannot be vectorized | 36893 |
| MissedDetails: loop not vectorized | 4377 |
| NonReductionValueUsedOutsideLoop: loop not vectorized: value that could not be identified as reduction is used outside the loop | 3944 |
| CantComputeNumberOfIterations: loop not vectorized: could not determine number of loop iterations | 3420 |
| NoInductionVariable: loop not vectorized: loop induction variable could not be identified | 2846 |
| UnknownLatchExitCountEarlyExitLoop: loop not vectorized: Cannot vectorize early exit loop | 2152 |
| NoCFGForSelect: loop not vectorized: Control flow cannot be substituted for a select | 1742 |
| EarlyExitTooManySuccessors: loop not vectorized: Incorrect number of successors from early exiting block | 1360 |

The pipeline is the LLVM 23 O2 per-module pipeline over the linked module.

- **Function specialization** is enabled inside IPSCCP but makes no clones on any benchmark. `-Xllvm -force-specialization` produces about 20,000 clones on Octane Richards, so the pass runs and its profitability thresholds reject our candidates.
- **GlobalOpt's static-constructor evaluator** never runs. The program has no `llvm.global_ctors`, because module initialization runs from `main`.
- **Loop vectorization** applied once in the whole set: the `Float64Array` fill in `typed-array-counted`. The sum in the same workload is rejected because its FP reduction cannot be reordered. That is correct for JavaScript.
- **SLP vectorization** formed 74 trees and judged most candidates not beneficial.

The [specializer design](../docs/design/specializer.md) draws its plan from these numbers.

### Loop clobbers and constant-argument sites

[Run 47381139511](https://github.com/Rajaniraiyn/tsllvm/actions/runs/47381139511), on a newer main than the tables above. The totals moved with main: 84.8% inlined, 13.6% general.

General sites whose arguments are all constants after optimization. These are candidates for folding or build-time execution, where the entry is idempotent:

| Entry point | Constant-argument general sites | General | Memory |
| --- | ---: | ---: | --- |
| `tsllvm_rt_realm_get` | 2110 | 2116 | any |
| `tsllvm_rt_throw_error` | 295 | 295 | any |
| `tsllvm_rt_regexp_new` | 14 | 14 | any |
| `tsllvm_rt_builtin_tty` | 10 | 5 | any |
| `tsllvm_rt_cell` | 8 | 18 | any |
| `tsllvm_rt_builtin_url` | 4 | 2 | any |
| `tsllvm_rt_unary_tonumeric` | 3 | 744 | any |
| `tsllvm_rt_builtin_fs` | 2 | 2 | any |
| `tsllvm_rt_truthy` | 1 | 5413 | read |

There are 6 such sites across all three sets. So folding candidates among general sites have partly constant arguments, such as a constant key with an unknown receiver, not all-constant ones.

Calls that may write memory inside loops of program code, on hot paths. LICM and GVN must assume each one clobbers every load in its loop. The last column lists what the callee's body calls that LLVM cannot see through:

| Callee | Calls in loops | Memory | Opaque calls in its body |
| --- | ---: | --- | --- |
| `rx_character_class` | 2095 | any | – |
| `(indirect)` | 1957 | – | – |
| `tsllvm_rt_invoke_not_callable` | 1933 | any | – |
| `tsllvm_rt_object_get` | 1089 | any | `bcmp` |
| `compare_lt_slow` | 986 | any | – |
| `tsllvm_rt_invoke` | 526 | any | `(indirect)` |
| `big_box` | 517 | any | – |
| `big_add` | 511 | any | `calloc`, `free` |
| `tsllvm_rt_object_set_literal` | 484 | any | – |
| `rx_first_visit` | 440 | any | `calloc` |
| `numeric_sub_slow` | 432 | any | – |
| `assign_property` | 409 | any | – |
| `object_set_number_key` | 383 | any | – |
| `typed_array_write` | 376 | any | – |
| `array_push` | 254 | any | – |
| `add_slow` | 248 | any | – |
| `compare_ge_slow` | 192 | any | – |
| `compare_gt_slow` | 192 | any | – |
| `str_concat` | 192 | any | `getenv` |
| `define_own_or_throw` | 163 | any | `snprintf` |

Most of these writes are real, not missing attributes:

- The `_slow` arithmetic and comparison paths can run user code (`valueOf`, getters, proxies).
- `rx_*` is the RegExp matcher.
- The remaining calls write objects, elements or strings.

Declared attributes would have to be false to remove them. Two exceptions:

- `tsllvm_rt_invoke_not_callable` raises a TypeError but is not marked cold, so it counts as hot in 1,933 loop calls.
- `str_concat` reaches `getenv` through a lazily cached option.

For the rest, the lever is loop versioning ([#1071](https://github.com/Rajaniraiyn/tsllvm/issues/1071)): guard the loop on number or plain-object operands, so that the slow calls are not in the fast loop.

## Program text placement (2026-12-04)

Issue #1064. Before this change, the linked module emitted runtime functions ahead of program functions. On the base compiler (main `036b471c`) and the compiler from #1049, both workloads produce identical normalized `objdump` for every `tsjs_*` function. The only difference is one string-constant address. #1049 changes only seven RegExp helpers, which neither workload calls. Those helpers sit ahead of the program, so every program function moved by 352 bytes (octane-richards) or 368 bytes (octane-deltablue), and each landed at a different offset within its 64-byte line. The typed-build gate then swung on unchanged code. Richards NaN-box measured −1.8% on #1048 and +1.5% on #1049, on the same program code, and two rows failed the +2% bound.

Local paired runs (i7-13620H, 25 rounds, deltablue NaN-box, annotated against erased):

| Build | Annotated vs erased |
| --- | --- |
| Base compiler | −0.5% |
| #1049 compiler | +1.2% |
| Both with `-Xllvm -align-all-functions=6` | +0.2% / +0.0% |

Two choices were considered:

- **Align every function to 64 bytes.** This held the offsets, at a cost of about 45 KB (+0.5%) on deltablue.
- **Place program text first.** The backend tags runtime and provider functions before linking the program in. Just before machine-code emission it moves them behind the program functions and aligns the first ordinary program function to 64 bytes. Emitted LLVM IR and bitcode keep the optimizer's order.

Placing program text first costs at most 63 bytes of padding and adds no padding between functions, so it was chosen.

Runtime functions that LLVM marks cold already go to the linker's unlikely text, which precedes ordinary text. So the order is:

1. cold code;
2. startup objects;
3. program code, starting on a line;
4. runtime functions that call program code directly, each starting on a line;
5. warm runtime code, starting on a line.

A hidden test option, `-tsllvm-runtime-padding=N`, adds an uncalled runtime function of about N bytes ahead of both the warm and the cold runtime text. On deltablue, builds with N=16 and N=400 moved the first program function by 320 bytes, and none of the 138 `tsjs_*` functions changed its address modulo 64. The driver test `runtime_code_size_does_not_move_program_functions` checks the same property on `bench/typed/octane-deltablue.ts`.

**Entry functions (follow-up).** After #1065, #1049 failed the gate on a different row: annotated-arithmetic under forced misses, jsc, at +6.2% [+6.0%, +6.4%] against a +6.0% bound. On #1065, #1047 and #1067 the same row measured +3.4%, +3.6% and +2.5%. Annotated-arithmetic keeps no `tsjs_*` function out of line except its heap-root table: its whole top level is inlined into the runtime's `main`. `main` carried the runtime tag, so it was placed among the warm runtime functions. Built locally with the main and #1049 compilers, `main` sat at 0xc2ce0 and 0xc2e40, offsets 32 and 0 within the line. Tagging runtime code alone does not describe where program code ends up after inlining.

After linking, the backend now also marks each runtime function that calls a program function directly. These functions are emitted after the program functions and before the remaining runtime, each aligned to 64 bytes. On annotated-arithmetic that set is `main` alone. With padding of 16 and 400 bytes, `main` sits at 0x35a00 and 0x35b40, both at offset 0. The driver test now compares `main` along with the `tsjs_*` functions. The added cost is at most 63 bytes per entry function.

Warm runtime text now also starts on a line, so its offsets no longer depend on how large the program is. The gate's erased and annotated builds still lay out the runtime differently, though. Whole-program optimization specializes some runtime bodies per program. On deltablue jsc, `get_property_with_plan` is 1,503 bytes in the erased build and 1,014 bytes in the annotated build. Of the 1,299 warm runtime functions, the 1,210 that follow it then sit at different offsets within their lines. The first #1075 bench run failed deltablue jsc at +2.5% [+2.2%, +2.6%] against +2.0%. That row measured +1.1% on #1065 and −0.6% on #1049. Holding runtime offsets fixed across such builds would need every runtime body whose size depends on the program aligned, or the hot runtime functions ordered first. That is the hotness-ordering item below.

Not done here: ordering warm runtime functions by measured hotness. Without a profile, the compiler cannot tell which runtime functions are hot. Placing program code first makes that ordering independent of the program's offsets.

## Library workload attribution (2026-12-04)

[#1019](https://github.com/Rajaniraiyn/tsllvm/issues/1019). The survey's
long-running drivers are slower than Node in steady state: at 10x, long-marked
4.72 s against 0.36 s, long-lodash 11.11 s against 1.00 s, long-async 2.91 s
against 0.99 s (CI `ci:survey`, single runs). The profiles below attribute
the 1x runs.

**Method.** The CI compiler artifact of main at `bfc949400` built each driver
with `-g` (default `-O2`, NaN-box). No `perf` or `valgrind` was available, so an
`LD_PRELOAD` sampler armed `ITIMER_PROF` at 0.5 ms of CPU time and recorded a
`backtrace()` per sample; `llvm-symbolizer --inlining` resolved the compiled
program and its LTO-inlined runtime, and `dladdr` resolved libc. Samples
whose innermost frame is an unexported libc routine (`memcpy`, `memset`,
`memcmp`) are charged to their first named caller. One run each on an Intel
i7-13620H: long-async 521 samples, long-lodash 1,994, long-marked 981. Every
sample resolved to a named function or to the anonymous pages of the runtime
RegExp emitter.

**Where the time is (innermost frame).**

| Workload | Runtime C | libc | Compiled JS | Runtime-emitted RegExp code |
| --- | ---: | ---: | ---: | ---: |
| long-async | 71.8% | 20.7% | 6.7% | |
| long-lodash | 62.2% | 14.2% | 22.5% | |
| long-marked | 53.5% | 23.0% | 11.3% | 10.7% |

**By cause.** Each sample goes to the innermost frame that names a cause;
libc frames go to their caller.

| Cause | long-async | long-lodash | long-marked |
| --- | ---: | ---: | ---: |
| RegExp matching (emitted code and its helpers) | | | 37.8% |
| RegExp built-ins and pattern compilation | | | 6.7% |
| Property lookup, definition and shape transitions | 25.9% | 36.6% | 24.8% |
| Map/Set operations | 24.2% | 0.5% | 0.3% |
| Collector (marking, sweeping, `madvise`) | 14.0% | 4.9% | 3.2% |
| Allocation (`malloc`, heap pages) | 6.5% | 4.1% | 6.5% |
| Promise jobs and async resumption | 12.3% | | |
| Loose and strict equality | | 11.6% | 0.8% |
| Number to string and other conversions | 2.1% | 8.4% | 2.0% |
| Array element operations and sort | 2.7% | 6.1% | 2.1% |
| Compiled JS (own code) | 6.7% | 22.5% | 10.1% |

**Named causes, largest first.**

1. *Array element stores into holes and at `length` take the string-keyed
   path* (long-lodash, 21.4% inclusive in `assign_property`). lodash fills
   `Array(n)` results (`arrayMap` 7.6%, `baseTimes` 3.1%, `baseMap` 2.4%) and
   appends (`arrayPush` 2.8%, `Array.prototype.push` 3.9%).
   `tsllvm_rt_object_set_number_key` only handles an existing dense element.
   A hole or append falls to `assign_property`, which converts the index to a
   string (`num_to_str` 4.4% self), looks it up through the prototype chain
   (`own_index`/`dictionary_index` on the dictionary-mode `Array.prototype`)
   and defines it.
2. *RegExp backtracking snapshots copy the whole register file* (long-marked,
   15.4%). Every `push` copies all capture, counter and lookaround registers
   into the choice frame and every `pop` copies them back (`memcpy` 10.4%,
   helpers 5.0%). marked's inline-text and autolink patterns have dozens of
   registers. The runtime-emitted matcher also calls an out-of-line helper
   for every register read and write (`get` 2.8%, `set` 1.8%).
3. *`typeof x == "lit"` and `x != null` call generic loose equality*
   (long-lodash, 11.6%). lodash's `isSymbol` and `isObjectLike` (run by every
   `orderBy` comparison) build the `typeof` string, then `loose_eq` →
   `strict_eq` → `memcmp`, since `"object"`, `"number"` and `"symbol"` all
   have six units.
4. *Ordered hash table rehashes on delete-insert churn* (long-async, 22.2%
   inclusive in `collection_rehash`). A table rehashed in place when live
   plus deleted buckets reached half the capacity. With 1,000 live entries in
   2,048 buckets, every 24th insertion rebuilt the table.
5. *Dictionary-mode prototype lookups and literal cache misses* (long-marked
   7.0% `dictionary_index`, 8.8% under `get_literal_miss`; long-async 11.2%
   in `own_index`). The remaining long-async property time is result-object
   and promise-capability creation (`new_capability` 5.8%).

**Hot sites by what compile time can settle.** "Static" means the
compiler can prove the case and emit the direct path; "guard" means a cheap
check with the general path as fallback; "dynamic" means only run-time data
decides.

| Cause | Hot sites | Static | Guard | Dynamic | What beating Node needs |
| --- | ---: | ---: | ---: | ---: | --- |
| Array element add (lodash) | 6 | 3 receivers are a fresh local `Array(n)` or `[]` (`arrayMap`, `baseTimes`, `baseMap`) | 3 receivers are parameters or loaded values (`arrayPush`, `baseSortBy`, `result[key].push`); every site also needs the no-indexed-prototype watchpoint | 0 | Compile fill loops over a fresh array to inline dense stores with the capacity known from `Array(n)` and the watchpoint test hoisted out of the loop; inline `push` on a guarded array receiver. The runtime fast path (#1048) removes the string-keyed walk but still calls per store. |
| RegExp backtracking and matching (marked) | 75 patterns | 75: the set is fixed for any number of documents (75 for 150), built at module init from string constants by marked's `edit().replace().getRegex()` | 0 | 0 patterns; inputs are dynamic | Evaluate the module-init pattern construction at compile time so these become AOT matchers with LTO-inlined helpers instead of runtime-emitted code with a helper call per step; then live-register analysis to drop trail records, first-unit and literal search filters, and a non-backtracking mode for regular patterns. The trail (#1049) only removes the snapshot copies. |
| `typeof x == "lit"`, `x != null` (lodash) | 3 (`isSymbol`, `isObjectLike` ×2) | 3: the operand shapes are syntactic | 0 | 0 | Fold to a tag test with no call; this is what optimized V8 code does, so it reaches parity on these sites. |
| Ordered hash churn (async) | 5 (`has`, `get`, `set`, `delete`, `keys().next()`) | 5: `cache` is a module-scope `const` holding `new Map()` | 0 | table contents | Fixed in #1047 (amortized growth). Beyond that: direct calls to the Map entries on the proven receiver, and an insertion-ordered dense entry array with compaction instead of one `malloc` per entry. |
| Prototype and literal-cache misses (marked) | not counted per site | marked's `rules` objects are module-init literals, so their shapes are known | method reads on `RegExp.prototype` and `Array.prototype` | | Prove the rule-object shapes or guard them; keep `Array.prototype` and `RegExp.prototype` out of dictionary mode or give their method reads a watchpoint cache. |
| Promise capabilities and collector (async) | 2 (`Promise.all`, `await null`) | the `await null` continuation and the batch array do not escape a batch | | | Place capabilities and per-batch arrays by escape (stack or region) instead of collecting them (#1042). |

Collector pauses are 3–14% at 1x and tracked by
[#1042](https://github.com/Rajaniraiyn/tsllvm/issues/1042).

**RegExp matcher against Node, per pattern.** A Node run of marked recorded
every `RegExp.prototype.exec` call (pattern, flags, input, `lastIndex`) for
150 documents: 75 patterns, 37,494 calls. A replay program constructs each
pattern with `new RegExp` and times its calls 20 times; Node and the native
build ran the same file. In total the native build took 726 ms and Node
102 ms (7.2x). The replay includes result arrays, so it covers about 70% of
long-marked's native time. Largest patterns:

| Native | Node | Ratio | Calls | Pattern (prefix) |
| ---: | ---: | ---: | ---: | --- |
| 156.6 ms | 7.9 ms | 19.7x | 1,800 | inline text `^(?:[A-Za-z0-9.+-]+(?=@)\|…\|(`+\|~+\|[^`~])(?:(?=[`~])\|…` |
| 52.0 ms | 1.7 ms | 31.1x | 1,800 | autolink `^(?:mailto:[A-Za-z0-9._+-]+@…\|xmpp:…` |
| 44.6 ms | 18.5 ms | 2.4x | 600 | paragraph `^(?! {0,3}(?:[*+-]\|\d{1,9}[.)]) \|…` |
| 32.2 ms | 2.0 ms | 16.1x | 2,100 | emphasis left delimiter `/^(?:\*+(?:((?!\*)(?!~)[\p{P}\p{S}])…/u` |
| 28.6 ms | 2.1 ms | 13.4x | 3,135 | ` \|` sticky |
| 25.7 ms | 1.6 ms | 15.9x | 750 | table header `^ *([^\n ].*)\n {0,3}((?:\| *)?:?-+:? *…` |
| 22.3 ms | 6.1 ms | 3.7x | 1,950 | blank line `^(?:[ \t]*(?:\n\|$))+` |
| 20.4 ms | 0.7 ms | 30.8x | 300 | link `\[(?:[^\[\]`]\|(?<a>`+)[^`]+\k<a>(?!`))*?\]\(…/g` |
| 20.3 ms | 1.1 ms | 18.6x | 1,800 | escape test `[<>"']\|&(?!(#\d{1,7}\|#[Xx][a-fA-F0-9]{1,6}\|\w+);)` |

Patterns with many capture, counter and lookaround registers and lazy or
nested quantifiers are 15–31x slower. Unanchored scans (`[<>"']…`, `\|/g`)
are 10–19x slower: the search loop calls the matcher at every start position
and clears all registers each time, with no first-unit filter.
