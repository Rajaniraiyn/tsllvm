const clock = {
  hour: "numeric", minute: "2-digit", second: "2-digit",
  fractionalSecondDigits: 3, timeZoneName: "short", timeZone: "UTC",
};
console.log(JSON.stringify(new Intl.DateTimeFormat("en-US", clock).formatToParts(125)));
const chinese = { calendar: "chinese", year: "numeric", month: "long", day: "numeric", timeZone: "UTC" };
console.log(JSON.stringify(new Intl.DateTimeFormat("zh-CN", chinese).formatToParts(0)));
const styles = { dateStyle: "long", timeStyle: "short", hourCycle: "h24", timeZone: "+02:00" };
console.log(JSON.stringify(new Intl.DateTimeFormat("ar-EG", styles).formatToParts(0)));
console.log(JSON.stringify(new Intl.DateTimeFormat("en-US", { timeZone: "UTC" }).formatToParts(0)));
try {
  new Intl.DateTimeFormat("en-US").formatToParts(Infinity);
} catch (error) {
  console.log(error.name, error.message);
}
