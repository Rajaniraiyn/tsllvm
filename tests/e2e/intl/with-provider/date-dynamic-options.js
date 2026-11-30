const trace = [];
const options = {
  get localeMatcher() { trace.push("matcher"); return "lookup"; },
  get calendar() { trace.push("calendar"); return "buddhist"; },
  get numberingSystem() { trace.push("numbers"); return "thai"; },
  get hour12() { trace.push("hour12"); return false; },
  get hourCycle() { trace.push("cycle"); return "h12"; },
  get timeZone() { trace.push("zone"); return "Asia/Bangkok"; },
  get year() { trace.push("year"); return "numeric"; },
  get month() { trace.push("month"); return "long"; },
  get day() { trace.push("day"); return "2-digit"; },
  get hour() { trace.push("hour"); return "2-digit"; },
  get minute() { trace.push("minute"); return "2-digit"; },
  get timeZoneName() { trace.push("zoneName"); return "longOffset"; },
};
function instant() { trace.push("instant"); return 0; }
console.log(new Intl.DateTimeFormat(["zxx", "th-TH"], options).format(instant()));
console.log(trace.join(","));
const styles = { dateStyle: "full", timeStyle: "short", hourCycle: "h24", timeZone: "UTC" };
console.log(new Intl.DateTimeFormat("en-GB", styles).format(0));
const date = { day: "2-digit", month: "long", year: "numeric", timeZone: "UTC" };
console.log(new Date(0).toLocaleDateString("de-DE", date));
const time = { minute: "2-digit", hour: "numeric", hour12: true, timeZone: "+05:30" };
console.log(new Date(0).toLocaleTimeString("ja-JP", time));
const zone = { timeZone: "UTC", calendar: "iso8601", numberingSystem: "latn" };
console.log(new Date(0).toLocaleString("en-US", zone));
console.log(new Date(NaN).toLocaleDateString("!", { get timeZone() { throw "unexpected"; } }));
try {
  new Date(0).toLocaleDateString("de-DE", { timeStyle: "full" });
} catch (error) {
  console.log(error.name, error.message);
}
try {
  new Intl.DateTimeFormat("en-US", { timeZone: "Invalid/Zone" }).format(instant());
} catch (error) {
  console.log(error.name, error.message);
}
console.log(trace.join(","));
