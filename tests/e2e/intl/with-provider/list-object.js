"use strict";

const List = Intl.ListFormat;
const formatter = new List("de-DE-u-nu-latn", { type: "disjunction", style: "short" });
const method = List.prototype.format;
console.log(List === Intl.ListFormat, List.name, List.length);
console.log(Object.keys(List.prototype).length, Object.prototype.toString.call(formatter));
console.log(JSON.stringify(formatter.resolvedOptions()));
console.log(formatter.format === method, method.name, method.length);
console.log(method.call(formatter, ["eins", "zwei"]));
console.log(JSON.stringify(formatter.formatToParts(["eins", "", "zwei"])));

class Subclass extends List {}
const other = new Subclass("ja-JP");
console.log(other instanceof List, other instanceof Subclass, other.format(["東京", "大阪"]));
const supported = List.supportedLocalesOf;
List.supportedLocalesOf = () => ["replacement"];
console.log(List.supportedLocalesOf("de-DE"), supported("de-DE"));
List.prototype.format = function () { return this.resolvedOptions().locale; };
console.log(new Intl.ListFormat("fr-FR").format(["x", "y"]));
console.log(method.call(formatter, ["eins", "zwei"]));
try {
  Intl.ListFormat({});
} catch (error) {
  console.log(error.name, error.message);
}
try {
  method.call({});
} catch (error) {
  console.log(error.name, error.message);
}
