// ToIntegerWithTruncation rejects NaN as well as the infinities.
const { PlainDate, PlainTime } = Temporal;
const cases = [
  ["PlainTime(NaN)", () => new PlainTime(NaN)],
  ["PlainTime(0, 'x')", () => new PlainTime(0, "x")],
  ["PlainTime(undefined, 5)", () => new PlainTime(undefined, 5)],
  ["PlainTime(Infinity)", () => new PlainTime(Infinity)],
  ["PlainTime.from({ hour: NaN })", () => PlainTime.from({ hour: NaN })],
  ["PlainTime.from({ hour: undefined, minute: 1 })", () => PlainTime.from({ hour: undefined, minute: 1 })],
  ["PlainTime#with({ second: NaN })", () => PlainTime.from("01:02:03").with({ second: NaN })],
  ["PlainDate(undefined, 1, 1)", () => new PlainDate(undefined, 1, 1)],
  ["PlainDate(2020, NaN, 1)", () => new PlainDate(2020, NaN, 1)],
  ["PlainDate.from({ year: NaN, month: 1, day: 1 })", () => PlainDate.from({ year: NaN, month: 1, day: 1 })],
  ["PlainDate.from({ year: 2020.7, month: 1, day: 1 })", () => PlainDate.from({ year: 2020.7, month: 1, day: 1 })],
];
for (const [label, run] of cases) {
  try {
    console.log(label, String(run()));
  } catch (error) {
    console.log(label, error.name);
  }
}
