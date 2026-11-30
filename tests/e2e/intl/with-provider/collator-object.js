const Collator = Intl.Collator;
console.log(Collator === Intl["Collator"], Collator.name, Collator.length);
console.log(Object.getOwnPropertyNames(Collator).join(" "));
console.log(Object.getOwnPropertyNames(Collator.prototype).join(" "));
console.log(Object.prototype.toString.call(Collator.prototype));

const swedish = new Collator("sv-SE", { numeric: true, caseFirst: "upper" });
const compare = swedish.compare;
console.log(compare === swedish.compare, compare.name, compare.length);
console.log(compare.call(null, "file2", "file10"), compare("ä", "z"));
console.log(JSON.stringify(swedish.resolvedOptions()));
console.log(JSON.stringify(Intl.Collator("de", { collation: "phonebk" }).resolvedOptions()));
console.log(JSON.stringify(Intl.Collator("de-u-co-emoji", { collation: "phonebk" }).resolvedOptions()));
console.log(JSON.stringify(Intl.Collator("de-u-co-emoji", { usage: "search", sensitivity: "base" }).resolvedOptions()));
console.log(JSON.stringify(Intl.Collator("sv-u-kn-kf-lower", { numeric: false, caseFirst: "upper" }).resolvedOptions()));
console.log(JSON.stringify(Intl.Collator("zh-Hant-TW").resolvedOptions()));
console.log(JSON.stringify(Intl.Collator("en-US", { collation: "SEARCH" }).resolvedOptions()));

class Derived extends Collator {}
const derived = new Derived("en-US");
console.log(derived instanceof Derived, derived instanceof Collator, derived.compare("a", "b"));

const accessor = Object.getOwnPropertyDescriptor(Collator.prototype, "compare");
try {
  accessor.get.call({});
} catch (error) {
  console.log(error.name, error.message);
}
try {
  Collator.prototype.resolvedOptions.call(null);
} catch (error) {
  console.log(error.name, error.message);
}

Object.defineProperty(Collator.prototype, "compare", {
  configurable: true,
  value() { return 42; },
});
console.log(new Intl.Collator("en-US").compare("a", "b"), compare("a", "b"));
Object.defineProperty(Collator.prototype, "compare", accessor);

const supported = Collator.supportedLocalesOf;
Collator.supportedLocalesOf = () => ["replacement"];
console.log(Intl.Collator.supportedLocalesOf("sv").join(" "));
console.log(supported(["sv", "zxx-ZZ", "sv"]).join(" "));
