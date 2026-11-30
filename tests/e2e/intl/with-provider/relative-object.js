"use strict";

const Relative = Intl.RelativeTimeFormat;
const formatter = new Relative("ar-EG-u-nu-arab", {
  numberingSystem: "latn", style: "short", numeric: "auto",
});
const savedFormat = Relative.prototype.format;
console.log(Relative === Intl.RelativeTimeFormat, Relative.name, Relative.length);
console.log(Object.keys(Relative.prototype).length, Object.prototype.toString.call(formatter));
console.log(JSON.stringify(formatter.resolvedOptions()));
console.log(JSON.stringify(new Relative("ar-EG-u-nu-latn", { numberingSystem: "roman" }).resolvedOptions()));
console.log(JSON.stringify(new Relative("ar-EG-u-nu-latn", { numberingSystem: "latn" }).resolvedOptions()));
console.log(formatter.format === savedFormat, savedFormat.length);
console.log(savedFormat.call(formatter, 1234.5, "days"));
console.log(JSON.stringify(formatter.formatToParts(-1, "day")));

class Derived extends Relative {}
const inherited = new Derived("fr-FR", { numeric: "auto" });
console.log(inherited instanceof Relative, inherited instanceof Derived, inherited.format(-1, "days"));
const savedSupported = Relative.supportedLocalesOf;
Relative.supportedLocalesOf = () => ["replacement"];
console.log(Relative.supportedLocalesOf("lkt"), savedSupported("lkt"));
Relative.prototype.format = function () { return this.resolvedOptions().locale; };
console.log(new Intl.RelativeTimeFormat("en-GB").format(2, "day"));
console.log(savedFormat.call(formatter, 2, "day"));
try {
  Intl.RelativeTimeFormat("en");
} catch (error) {
  console.log(error.name, error.message);
}
try {
  savedFormat.call(new Proxy(formatter, {}), 1, "day");
} catch (error) {
  console.log(error.name, error.message);
}
