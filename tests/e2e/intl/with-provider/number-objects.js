const NumberFormat = Intl.NumberFormat;
const formatter = new NumberFormat("de-DE", {
  style: "currency", currency: "eur",
  currencySign: "accounting", signDisplay: "never",
});
const saved = formatter.format;
console.log(NumberFormat === Intl.NumberFormat, saved === formatter.format, saved.name, saved.length);
console.log(saved("9007199254740993.25"), formatter.formatRange(12, 15));
console.log(JSON.stringify(formatter.resolvedOptions()));
const before = formatter.resolvedOptions();
before.locale = "changed";
console.log(formatter.resolvedOptions().locale);
const compact = NumberFormat("en-US", { notation: "compact" });
console.log(JSON.stringify(compact.resolvedOptions()));
class Derived extends NumberFormat {}
const derived = new Derived("ar-EG", { numberingSystem: "latn", maximumFractionDigits: 1 });
console.log(derived instanceof Derived, derived.resolvedOptions().numberingSystem, derived.format(22.25));
const receiver = Object.create(NumberFormat.prototype);
console.log(NumberFormat.call(receiver, "en-US") === receiver, receiver.format(1234));
const symbols = Object.getOwnPropertySymbols(receiver);
console.log(symbols[0].description, Object.getOwnPropertyDescriptor(receiver, symbols[0]).writable);
try {
  receiver.formatToParts(12);
} catch (error) {
  console.log(error.name, error.message);
}
try {
  NumberFormat.call(receiver);
} catch (error) {
  console.log(error.name, error.message);
}
NumberFormat.prototype.formatToParts = function () { return "replacement"; };
console.log(new Intl.NumberFormat("en-US").formatToParts(1));
NumberFormat.supportedLocalesOf = function () { return ["replacement"]; };
console.log(JSON.stringify(Intl.NumberFormat.supportedLocalesOf("en-US")));
