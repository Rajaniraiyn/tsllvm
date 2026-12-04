import assert from "node:assert/strict";
import { test } from "node:test";
import { bootstrapMedianInterval, comparePaired, identical, median, roundOrder } from "./bench-gate.ts";

const pairs = 31;
// Fixed jitter: the grid -1, -14/15, ..., 1 in a scrambled order, so the
// median of any `scaled` sample's ratios is exactly its factor.
const jitter = Array.from({ length: pairs }, (_, i) => ((i * 11) % pairs - 15) / 15);
const base = jitter.map((j) => 400 * (1 + 0.01 * j));
const scaled = (factor: number, noise: number) =>
  base.map((ms, i) => ms * factor * (1 + noise * jitter[(i * 7 + 3) % pairs]!));

test("alternates which build runs first", () => {
  assert.deepEqual([0, 1, 2, 3].map((i) => roundOrder(i, ["A", "B"])), [["A", "B"], ["B", "A"], ["A", "B"], ["B", "A"]]);
  assert.deepEqual(roundOrder(1, ["E", "A", "W"]), ["W", "A", "E"]);
});

test("median of odd and even samples", () => {
  assert.equal(median([3, 1, 2]), 2);
  assert.equal(median([4, 1, 3, 2]), 2.5);
});

test("equal builds under runner noise of up to 8% never fail", () => {
  const other = scaled(1, 0.08);
  // Single pairs in this sample exceed both bounds, as the noisy medians did.
  assert.ok(other.some((ms, i) => ms / base[i]! > 1.067));
  for (const bound of [0.02, 0.06]) {
    const result = comparePaired(base, other, bound);
    assert.notEqual(result.verdict, "fail");
    assert.ok(result.low <= 1 && result.high >= 1, `interval ${result.low}..${result.high} excludes 1`);
  }
});

test("a single extreme pair does not fail the gate", () => {
  const other = [...base];
  other[5] = base[5]! * 3;
  assert.equal(comparePaired(base, other, 0.02).verdict, "within");
});

test("a real slowdown beyond the bound fails", () => {
  // The deliberately slowed check in #995 measured 10-90%.
  const result = comparePaired(base, scaled(1.1, 0.02), 0.06);
  assert.equal(result.verdict, "fail");
  assert.ok(result.low > 1.06);
  assert.equal(comparePaired(base, scaled(1.04, 0.005), 0.02).verdict, "fail");
});

test("a slowdown inside the bound passes, and one at the bound is inconclusive", () => {
  assert.equal(comparePaired(base, scaled(1.01, 0.005), 0.06).verdict, "within");
  assert.equal(comparePaired(base, scaled(1.02, 0.03), 0.02).verdict, "inconclusive");
});

test("alternating order cancels linear drift between equal builds", () => {
  // Every run is 1% slower than the one before it, for both builds alike.
  let clock = 0;
  const times = { A: [] as number[], B: [] as number[] };
  for (let i = 0; i < pairs; i++) {
    for (const build of roundOrder(i, ["A", "B"] as const)) times[build].push(100 * 1.01 ** clock++);
  }
  const result = comparePaired(times.A, times.B, 0.0);
  assert.notEqual(result.verdict, "fail");
  assert.ok(result.low < 1 && result.high > 1);
});

test("the interval is reproducible and ordered", () => {
  const ratios = scaled(1, 0.05).map((ms, i) => ms / base[i]!);
  const first = bootstrapMedianInterval(ratios);
  assert.deepEqual(bootstrapMedianInterval(ratios), first);
  assert.ok(first.low <= median(ratios) && median(ratios) <= first.high);
});

test("identical binaries report equal without timing", () => {
  assert.deepEqual(identical(0.06), { ratio: 1, low: 1, high: 1, pairs: 0, bound: 0.06, verdict: "identical" });
});

test("rejects unpaired samples", () => {
  assert.throws(() => comparePaired([1, 2], [1], 0.02));
});
