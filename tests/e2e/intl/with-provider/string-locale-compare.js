console.log("ä".localeCompare("z"));
console.log("ä".localeCompare("z", ["zz-ZZ", "sv-SE"]));
console.log("file2".localeCompare("file10", "en-US-u-kn"));
console.log("undefined".localeCompare());
console.log("✨".localeCompare("😀", "en-US", { collation: "emoji" }));
console.log("Café-au-lait".localeCompare("cafeaulait", "en-US", { usage: "search", sensitivity: "base", ignorePunctuation: true }));

const locales = {
  get length() { console.log("locale length"); return 1; },
  get 0() { console.log("locale entry"); return "sv"; },
};
function operand() {
  console.log("operand expression");
  return { toString() { console.log("operand string"); return "z"; } };
}
console.log("ä".localeCompare(operand(), locales));
try {
  console.log("a".localeCompare(Symbol("b"), locales));
} catch (error) {
  console.log(error.name, error.message);
}
