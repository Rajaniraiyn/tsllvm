// Paired timing statistics for the principle 6 gate in scripts/bench.ts.
//
// The builds run back to back in alternating order (A B, B A, A B, ...) on
// the same runner, so drift and cache warmth hit both equally. Each pair gives
// one ratio, other / base. The gate takes the median ratio and a percentile
// bootstrap 95% interval on that median, and fails only when the whole
// interval lies above 1 + bound: noise widens the interval instead of failing.

/**
 * Order of the builds in round `index`: as given on even rounds, reversed on
 * odd ones (A B, B A, ... or E A W, W A E, ...). Each build then runs before
 * and after the base equally often, which cancels linear drift.
 */
export function roundOrder<T>(index: number, builds: readonly T[]): T[] {
  return index % 2 ? builds.toReversed() : [...builds];
}

export function median(values: readonly number[]) {
  if (!values.length) throw new Error("median of no values");
  const sorted = values.toSorted((a, b) => a - b);
  const mid = Math.floor(sorted.length / 2);
  return sorted.length % 2 ? sorted[mid]! : (sorted[mid - 1]! + sorted[mid]!) / 2;
}

/** Deterministic PRNG (mulberry32), so a gate verdict is reproducible from its samples. */
function random(seed: number) {
  let state = seed >>> 0;
  return () => {
    state = (state + 0x6d2b79f5) >>> 0;
    let t = state;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 2 ** 32;
  };
}

/** Percentile bootstrap interval on the median of `values`. */
export function bootstrapMedianInterval(values: readonly number[], { level = 0.95, resamples = 10_000, seed = 0x5eed } = {}) {
  if (values.length < 2) throw new Error("bootstrap needs at least two values");
  const next = random(seed);
  const medians = new Float64Array(resamples);
  const sample = Array.from({ length: values.length }, () => 0);
  for (let r = 0; r < resamples; r++) {
    for (let i = 0; i < values.length; i++) sample[i] = values[Math.floor(next() * values.length)]!;
    medians[r] = median(sample);
  }
  medians.sort();
  const tail = (1 - level) / 2;
  return {
    low: medians[Math.floor(tail * resamples)]!,
    high: medians[Math.min(resamples - 1, Math.ceil((1 - tail) * resamples) - 1)]!,
  };
}

export type Verdict = "identical" | "within" | "inconclusive" | "fail";

export interface Comparison {
  /** Median of other / base over the pairs; 1 when the binaries are identical. */
  ratio: number;
  low: number;
  high: number;
  pairs: number;
  bound: number;
  verdict: Verdict;
}

/**
 * Judge `other` against `base` from paired samples taken with `roundOrder`.
 * `bound` is the allowed slowdown as a fraction (0.02 for 2%). The result is
 * "fail" only when the 95% interval lies entirely above 1 + bound, "within"
 * when it lies entirely at or below it, and "inconclusive" (a pass) otherwise.
 */
export function comparePaired(base: readonly number[], other: readonly number[], bound: number): Comparison {
  if (base.length !== other.length) throw new Error("paired samples differ in length");
  const ratios = base.map((ms, i) => other[i]! / ms);
  const ratio = median(ratios);
  const { low, high } = bootstrapMedianInterval(ratios);
  const limit = 1 + bound;
  const verdict = low > limit ? "fail" : high <= limit ? "within" : "inconclusive";
  return { ratio, low, high, pairs: ratios.length, bound, verdict };
}

/** Byte-identical builds take the same time by definition and are not timed. */
export function identical(bound: number): Comparison {
  return { ratio: 1, low: 1, high: 1, pairs: 0, bound, verdict: "identical" };
}
