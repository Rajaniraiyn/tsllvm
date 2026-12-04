const { PlainTime } = Temporal;
const reads = [];
const clamped = PlainTime.from({
  get hour() {
    reads.push("hour");
    return 1024.5;
  },
  get microsecond() {
    reads.push("microsecond");
    return -123;
  },
  get minute() {
    reads.push("minute");
    return 58.9;
  },
}, {
  get overflow() {
    reads.push("overflow");
    return "constrain";
  },
});
console.log(reads.join(","), clamped.toString());

const time = PlainTime.from("2000-02-29T23:59:59.987654321");
console.log(time.hour, time.minute, time.second, time.millisecond, time.microsecond, time.nanosecond);
console.log(time.add("PT0.02S").toJSON(), time.subtract({ hours: 24 }).equals(time));
console.log(time.round("minute").toString(), time.toString({ smallestUnit: "millisecond" }));
console.log(PlainTime.compare(time, clamped), time.since("23:59:59", { smallestUnit: "microsecond" }).toString());
console.log(time.with({ minute: -1, nanosecond: 99999999 }).toJSON());

class DerivedTime extends PlainTime {}
const derived = new DerivedTime(5.9, undefined, 2);
console.log(derived instanceof DerivedTime, derived.toJSON(), PlainTime.from(derived) === derived);
Temporal.PlainTime = 0;
console.log(Temporal.PlainTime, Object.prototype.toString.call(new PlainTime()));

for (const fail of [
  () => PlainTime(),
  () => new PlainTime(256),
  () => PlainTime.from({ minute: 60 }, { overflow: "reject" }),
  () => PlainTime.from("01:23Z"),
  () => time.with(new PlainTime()),
  () => time.round({ smallestUnit: "minute", roundingIncrement: 7 }),
  () => Object.getOwnPropertyDescriptor(PlainTime.prototype, "hour").get.call({}),
]) {
  try {
    fail();
  } catch (error) {
    console.log(error.name);
  }
}
