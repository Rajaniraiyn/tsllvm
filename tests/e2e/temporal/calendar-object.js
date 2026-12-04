// ToTemporalCalendarIdentifier takes the calendar of a Temporal object.
const { Duration, PlainDate, PlainTime } = Temporal;
const date = PlainDate.from("2020-01-01");
const cases = [
  ["from bag with PlainDate calendar", () => PlainDate.from({ year: 2020, month: 2, day: 3, calendar: date })],
  ["from bag with date string calendar", () => PlainDate.from({ year: 2020, month: 2, day: 3, calendar: "2020-01-01" })],
  ["from bag with PlainTime calendar", () => PlainDate.from({ year: 2020, month: 2, day: 3, calendar: PlainTime.from("01:00") })],
  ["from bag with Duration calendar", () => PlainDate.from({ year: 2020, month: 2, day: 3, calendar: Duration.from("P1D") })],
  ["withCalendar(PlainDate)", () => date.withCalendar(date)],
  ["constructor with PlainDate calendar", () => new PlainDate(2020, 1, 1, date)],
];
for (const [label, run] of cases) {
  try {
    console.log(label, String(run()));
  } catch (error) {
    console.log(label, error.name);
  }
}
