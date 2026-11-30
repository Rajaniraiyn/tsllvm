const zone = { timeZone: "UTC" };
console.log(new Intl.DateTimeFormat("en-US", zone).formatRange(86400000, 0));
console.log(JSON.stringify(new Intl.DateTimeFormat("en-US", zone).formatRangeToParts(0, 86400000)));
console.log(JSON.stringify(new Intl.DateTimeFormat("en-US", zone).formatRangeToParts(0, 1)));
const old = { timeZone: "UTC", year: "numeric", month: "long", day: "numeric" };
console.log(new Intl.DateTimeFormat("en-GB", old).formatRange(-12220070400000, -12219206400000));
const clock = { timeZone: "+05:30", hour: "numeric", minute: "numeric", hourCycle: "h11" };
console.log(new Intl.DateTimeFormat("en-US", clock).formatRange(0, 3600000));
const trace = [];
const start = { valueOf() { trace.push("start"); return NaN; } };
const end = { valueOf() { trace.push("end"); return 1; } };
try {
  new Intl.DateTimeFormat("en-US", zone).formatRange(start, undefined);
} catch (error) {
  console.log(error.name, error.message);
}
console.log(trace.join(","));
try {
  new Intl.DateTimeFormat("en-US", zone).formatRangeToParts(start, end);
} catch (error) {
  console.log(error.name, error.message);
}
console.log(trace.join(","));
