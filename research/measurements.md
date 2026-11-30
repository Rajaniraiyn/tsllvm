# Architecture measurements

## Conformance

The full Test262 reports below count execution variants, including strict
and sloppy runs. Both use Test262 revision `4e4505c343d64b3c25da2338f2594504b0728594`.
The newer full run predates the async completion harness change in
[#103](https://github.com/Rajaniraiyn/tsllvm/pull/103).

| Full run | Pass | Fail | Compile unsupported | Crash | Timeout | Total |
|---|---:|---:|---:|---:|---:|---:|
| Initial published ratchet at `8221d90` [#43](https://github.com/Rajaniraiyn/tsllvm/pull/43) | 38,155 | 13,713 | 42,828 | 1 | 6 | 94,703 |
| Main at `ea13729`, sum of all 32 `-O2` artifacts [run 46436948259](https://github.com/Rajaniraiyn/tsllvm/actions/runs/46436948259) | 57,798 | 15,231 | 21,656 | 1 | 17 | 94,703 |

Main at `a6e5679` requires 38,166 variants in
[`conformance/test262-exec.txt`](../conformance/test262-exec.txt).
All expected passes held in the newer full report. The ratchet counts the
variants checked into the repository and grows through verified proposals.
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
