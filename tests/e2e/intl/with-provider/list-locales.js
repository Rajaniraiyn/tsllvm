function format(locales, options, items) {
  return new Intl.ListFormat(locales, options).format(items);
}

function parts(locales, options, items) {
  return new Intl.ListFormat(locales, options).formatToParts(items);
}

console.log(format(["zz", "de-DE", "en-US"], { type: "disjunction" }, ["Apfel", "Birne", "Pflaume"]));
console.log(format("es-ES", { type: "conjunction" }, ["mango", "higo"]));
console.log(format("ja-JP-u-nu-latn", { type: "unit", style: "short" }, ["東京", "京都", "大阪"]));
console.log(JSON.stringify(parts("ar-EG", undefined, ["ألف", "", "باء"])));
console.log(JSON.stringify(Intl.ListFormat.supportedLocalesOf(
  ["zz-ZZ", "de-DE-u-nu-latn", "ja-JP", "DE-de-u-nu-latn"],
  { localeMatcher: "lookup" },
)));

function values() {
  console.log("values");
  return ["eins", "zwei"];
}

const requests = {
  get length() { console.log("length"); return 1; },
  get 0() { console.log("locale"); return "de-DE"; },
};
const options = {
  get localeMatcher() { console.log("matcher"); return "lookup"; },
  get type() { console.log("type"); return "disjunction"; },
  get style() { console.log("style"); return "long"; },
};
console.log(new Intl.ListFormat(requests, options).format(values()));
try {
  new Intl.ListFormat("bad_tag", options).format(values());
} catch (error) {
  console.log(error.name, error.message);
}
try {
  new Intl.ListFormat(requests, null).format(values());
} catch (error) {
  console.log(error.name, error.message);
}
try {
  new Intl.ListFormat(requests, { type: "conjunction", style: "unknown" }).format([]);
} catch (error) {
  console.log(error.name, error.message);
}
