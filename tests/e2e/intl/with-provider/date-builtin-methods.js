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
for (const date of dates) {
  console.log(date.toLocaleString(), date.toLocaleDateString(), date.toLocaleTimeString());
}
const date = new Date(0);
const dateMethod = ["toLocale", "DateString"].join("");
const datestring = Date.prototype[dateMethod];
console.log(datestring === date.toLocaleDateString, datestring.length, datestring.name);
console.log(datestring.call(date, "de-DE", { dateStyle: "long", timeZone: "UTC" }));
console.log(date.toLocaleTimeString("ja-JP", { timeStyle: "short", timeZone: "+05:30" }));
const formats = {
  get timeZone() { date.setTime(86400000); return "UTC"; },
  year: "numeric", month: "long", day: "numeric",
};
console.log(date.toLocaleString("en-US", formats), date.getTime());
console.log(datestring.call(new Date(NaN), "bad!", null));
try {
  datestring.call(new Proxy(date, {}));
} catch (error) {
  console.log(error.name, error.message);
}
Date.prototype.toLocaleDateString = function () { return "replacement"; };
console.log(date.toLocaleDateString(), new Date(0).toLocaleDateString());
console.log(datestring.call(date, "en-US", { timeZone: "UTC" }));
