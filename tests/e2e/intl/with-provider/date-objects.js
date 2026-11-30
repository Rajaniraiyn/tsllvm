const DateTimeFormat = Intl.DateTimeFormat;
const formatter = new DateTimeFormat("en-GB-u-ca-buddhist-hc-h12-nu-thai", {
  calendar: "gregory", numberingSystem: "latn", hourCycle: "h24",
  dateStyle: "medium", timeStyle: "short", timeZone: "+05:30",
});
const saved = formatter.format;
console.log(DateTimeFormat === Intl.DateTimeFormat, saved === formatter.format, saved.name, saved.length);
console.log(saved(0), formatter.formatRange(0, 3600000));
console.log(JSON.stringify(formatter.resolvedOptions()));
const again = formatter.resolvedOptions();
again.locale = "changed";
console.log(formatter.resolvedOptions().locale);
class Derived extends DateTimeFormat {}
const derived = new Derived("en-US-u-hc-h23", {
  hourCycle: "h23", timeZone: "UTC", weekday: "short", year: "numeric",
  month: "2-digit", day: "2-digit",
});
console.log(derived instanceof Derived, JSON.stringify(derived.resolvedOptions()));
const legacy = Object.create(DateTimeFormat.prototype);
console.log(DateTimeFormat.call(legacy, "en-US", { timeZone: "UTC" }) === legacy, legacy.format(0));
const symbols = Object.getOwnPropertySymbols(legacy);
console.log(symbols[0].description, Object.getOwnPropertyDescriptor(legacy, symbols[0]).enumerable);
try {
  legacy.formatToParts(0);
} catch (error) {
  console.log(error.name, error.message);
}
try {
  DateTimeFormat.prototype.resolvedOptions.call({});
} catch (error) {
  console.log(error.name, error.message);
}
DateTimeFormat.prototype.formatToParts = function () { return "replacement"; };
console.log(new Intl.DateTimeFormat("en-US").formatToParts(0));
DateTimeFormat.supportedLocalesOf = function () { return ["replacement"]; };
console.log(JSON.stringify(Intl.DateTimeFormat.supportedLocalesOf("en-US")));
