const { Instant } = Temporal;
const parsed = Instant.from({
  [Symbol.toPrimitive](hint) {
    console.log(hint);
    return "1970-01-01T01:00:01.234567890+01:00";
  },
});
const negative = Instant.fromEpochNanoseconds("-1");
console.log(parsed.epochNanoseconds.toString(), negative.epochMilliseconds);
console.log(negative.toJSON(), parsed.round("millisecond").toString());
console.log(parsed.subtract({ milliseconds: 34 }).toString({ fractionalSecondDigits: 3 }));
console.log(negative.until(parsed, { smallestUnit: "milliseconds" }).toString());
console.log(Instant.compare(negative, parsed), Instant.from(parsed).equals(parsed));

const reads = [];
console.log(parsed.toString({
  get smallestUnit() {
    reads.push("smallestUnit");
    return "minute";
  },
  get timeZone() {
    reads.push("timeZone");
    return "-0130";
  },
}), reads.join(","));

class Derived extends Instant {}
const derived = new Derived(-8640000000000000000000n);
console.log(derived instanceof Derived, derived.epochNanoseconds.toString());
console.log(Instant.fromEpochMilliseconds(8640000000000000).toJSON());
Temporal.Instant = "replacement";
console.log(Temporal.Instant, new Instant(true).epochNanoseconds.toString());

for (const fail of [
  () => Instant(0n),
  () => new Instant(0),
  () => Instant.fromEpochMilliseconds(0.5),
  () => new Instant(8640000000000000000001n),
  () => parsed.add({ days: 1 }),
  () => parsed.round({ smallestUnit: "hour", roundingIncrement: 5 }),
  () => Object.getOwnPropertyDescriptor(Instant.prototype, "epochNanoseconds").get.call({}),
]) {
  try {
    fail();
  } catch (error) {
    console.log(error.name);
  }
}
