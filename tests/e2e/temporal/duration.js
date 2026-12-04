const { Duration } = Temporal;
const bagReads = [];
const duration = Duration.from({
  get hours() {
    bagReads.push("hours");
    return 2;
  },
  get minutes() {
    bagReads.push("minutes");
    return 15;
  },
});
console.log(bagReads.join(","), duration.toString(), duration.sign, duration.blank);
console.log(duration.add("PT45M").toJSON(), duration.with({ minutes: 0 }).toString());
console.log(duration.negated().abs().toString());
console.log(Duration.from("PT1.234S").toString({ fractionalSecondDigits: 2, roundingMode: "ceil" }));

class CustomDuration extends Duration {}
const custom = new CustomDuration(0, 0, 0, 1);
console.log(custom instanceof CustomDuration, custom.days, new Duration().blank);
console.log(Object.prototype.toString.call(Temporal), Object.prototype.toString.call(custom));
const saved = Temporal.Duration;
Temporal.Duration = "replacement";
console.log(Temporal.Duration, new saved().toString());

try {
  new saved(1, -1);
} catch (error) {
  console.log(error.name);
}
try {
  const getHours = Object.getOwnPropertyDescriptor(Duration.prototype, "hours").get;
  getHours.call({});
} catch (error) {
  console.log(error.name);
}
