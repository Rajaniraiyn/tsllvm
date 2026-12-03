const PlainDate = Temporal[["Plain", "Date"].join("")];
const reads = [];
const leap = PlainDate.from({
  get calendar() {
    reads.push("calendar");
    return "2024-02-29[u-ca=iso8601]";
  },
  get day() {
    reads.push("day");
    return 1000;
  },
  get month() {
    reads.push("month");
    return undefined;
  },
  get monthCode() {
    reads.push("monthCode");
    return "M02";
  },
  get year() {
    reads.push("year");
    return 2024.9;
  },
}, {
  get overflow() {
    reads.push("overflow");
    return "constrain";
  },
});
console.log(reads.join(","), leap.toJSON(), leap.monthCode, leap.calendarId);
console.log(leap.dayOfWeek, leap.dayOfYear, leap.weekOfYear, leap.yearOfWeek);
console.log(leap.daysInWeek, leap.daysInMonth, leap.daysInYear, leap.monthsInYear, leap.inLeapYear);
console.log(leap.add("P1Y").toString(), leap.subtract({ days: 1 }).toString());
console.log(leap.with({ year: 2025 }).toString({ calendarName: "critical" }));
console.log(leap.until("2024-03-03").toString(), PlainDate.compare(leap, "2024-02-28"));
console.log(leap.withCalendar("2024-02-29").equals(new PlainDate(2024, 2, 29, "ISO8601")));

class DerivedDate extends PlainDate {}
const derived = new DerivedDate(2021, 1, 1);
console.log(derived instanceof DerivedDate, derived.yearOfWeek, derived.weekOfYear);
console.log(derived.era, derived.eraYear, PlainDate.from(derived) === derived);
Temporal.PlainDate = false;
console.log(Temporal.PlainDate, Object.prototype.toString.call(derived));

for (const fail of [
  () => PlainDate(2024, 2, 29),
  () => new PlainDate(2025, 2, 29),
  () => PlainDate.from({ day: 0, month: 2, year: 2024 }),
  () => PlainDate.from({ day: 1, month: 13, monthCode: "M12", year: 2024 }),
  () => PlainDate.from({ day: 1, monthCode: 2, year: 2024 }),
  () => PlainDate.from("2024-02-29T00:00Z"),
  () => leap.with(new Temporal.PlainTime()),
  () => Object.getOwnPropertyDescriptor(PlainDate.prototype, "year").get.call({}),
]) {
  try {
    fail();
  } catch (error) {
    console.log(error.name);
  }
}
