const comparisons = [
  ["de-DE-u-co-phonebk", { collation: "unknown" }, "ä", "ad"],
  ["de-DE-u-co-phonebk", { usage: "search", sensitivity: "base" }, "ä", "ae"],
  ["sv-SE-u-kn-true", { numeric: false }, "file2", "file10"],
  ["sv-SE-u-kf-lower", { caseFirst: "upper" }, "a", "A"],
  ["fr-FR", { sensitivity: "case" }, "é", "e"],
  ["fr-FR", { sensitivity: "accent" }, "é", "e"],
  ["th-TH", { ignorePunctuation: false }, "a-b", "ab"],
  ["th-TH", { ignorePunctuation: true }, "a-b", "ab"],
  ["en-US", { collation: "Emoji" }, "✨", "😀"],
];
for (const [locale, options, left, right] of comparisons) {
  console.log(new Intl.Collator(locale, options).compare(left, right));
}
console.log(new Intl.Collator("en-US", { collation: "SEARCH" }).compare("é", "e"));

const locales = {
  get length() { console.log("locale length"); return 1; },
  get 0() { console.log("locale entry"); return "sv-SE"; },
};
const options = {
  get usage() { console.log("usage"); return "sort"; },
  get localeMatcher() { console.log("localeMatcher"); return "lookup"; },
  get collation() { console.log("collation"); return undefined; },
  get numeric() { console.log("numeric"); return {}; },
  get caseFirst() { console.log("caseFirst"); return "false"; },
  get sensitivity() { console.log("sensitivity"); return "base"; },
  get ignorePunctuation() { console.log("ignorePunctuation"); return true; },
};
function operand() {
  console.log("operand expression");
  return { toString() { console.log("operand string"); return "file10"; } };
}
console.log(Intl.Collator(locales, options).compare("file-2", operand()));
console.log("file-2".localeCompare(operand(), locales, options));

try {
  new Intl.Collator("de", { collation: "bad_key" }).compare("x", operand());
} catch (error) {
  console.log(error.name, error.message);
}
try {
  "a".localeCompare("b", "en", { sensitivity: "invalid" });
} catch (error) {
  console.log(error.name, error.message);
}
try {
  "a".localeCompare("b", "en", null);
} catch (error) {
  console.log(error.name, error.message);
}
