# Baselines

Run the release compiler and one native workload:

```sh
bash scripts/measure-baseline.sh
```

The command prints CSV containing compiler wall time, binary size, runtime wall
time, and peak RSS when GNU `time` is available. RSS columns contain `NA` on the
portable fallback. Set `OUTPUT_DIR`, `TSLLVM`, or `TIME_BIN` to override their
defaults. Pass another TypeScript file as the first argument.

Measurements are comparative, not absolute. Use the same machine, toolchain,
power settings, and workload when comparing revisions. Run measurements without
concurrent builds or tests, warm up when needed, and compare several samples.
Conformance tests remain mandatory even when a change improves every measured
number.
