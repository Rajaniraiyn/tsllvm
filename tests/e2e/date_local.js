// difftest: tz UTC America/Los_Angeles Asia/Kolkata Australia/Lord_Howe
const dates = [
  new Date("1850-07-01T00:00:00.003Z"),
  new Date("2024-01-01T00:00:00.003Z"),
  new Date("2024-07-01T00:00:00.000Z"),
  new Date(2024, 2, 10, 2, 30),
  new Date(2024, 10, 3, 1, 30),
  new Date(2024, 3, 7, 1, 45),
  new Date(2024, 9, 6, 2, 15),
];
for (const d of dates) {
  console.log(d.toISOString(), d.toString(), d.toDateString(), d.toTimeString());
  console.log(d.toLocaleString(), d.toLocaleDateString(), d.toLocaleTimeString());
  console.log(d.getFullYear(), d.getMonth(), d.getDate(), d.getDay(), d.getYear(), d.getTimezoneOffset());
  console.log(d.getHours(), d.getMinutes(), d.getSeconds(), d.getMilliseconds());
}
for (const input of [
  "2024", "2024-07", "2024-02-29", "+010000-01-01", "-000001-01-01",
  "2024-02-30", "1", "Jan 12", "2024-01-01 1:2:3UTC", "2024-01-01T00:00:00Z\0ignored", "2024-04-05t20:21:22.1z", "2024-07-01T00:00:00.987654+1030",
  "2024-07-01T24:00:00.000Z", "2024-07-01T24:00:00.001Z", "2024-07-01T00:00:00",
  "2024-07-01T00:00:00+24:00", "2024-07-01T00:00:60Z", "-000000-01-01T00:00:00Z",
  "2024/07/01", "07/01/2024", "4 Dec 1995 12:30:00 GMT", "Jul 1 2024 2:01:03 PM PDT",
  "2024-07-01 01:23:45+05:30", "  2024-07-01  ", "hello",
]) console.log(Date.parse(input), new Date(input).getTime());
const roundTrip = new Date("2024-01-01T07:00:00Z");
console.log(Date.parse(roundTrip.toString()), Date.parse(roundTrip.toUTCString()));
console.log("" + roundTrip, +roundTrip);

const local = new Date(NaN);
console.log(local.toString(), local.toDateString(), local.toTimeString(), local.toLocaleString());
console.log(local.setDate(4), local.setFullYear(2024, 2, 10), local.toISOString());
console.log(local.setHours(2, 30), local.toISOString());
console.log(local.setMonth(9), local.setDate(6), local.setMinutes(15), local.setHours(2), local.toISOString());
console.log(local.setSeconds(62), local.setMilliseconds(-1), local.setYear(99), local.toISOString());
