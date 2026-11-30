console.log(JSON.stringify(Intl.getCanonicalLocales()));
console.log(JSON.stringify(Intl.getCanonicalLocales(["sh-RS", "hy-SU", "EN-us", "en-US"])));
const source = {
  get length() { console.log("length"); return 4; },
  get 0() {
    console.log("first");
    return { toString() { console.log("coerce"); return "de-latn-de"; } };
  },
  get 2() { console.log("third"); return "en-u-nu-arab"; },
  get 3() { console.log("fourth"); return "de-Latn-DE"; }
};
console.log(JSON.stringify(Intl.getCanonicalLocales(source)));
for (const input of [null, [10], "en--US", "a\u0000b", "en-\ud800"]) {
  try {
    Intl.getCanonicalLocales(input);
  } catch (error) {
    console.log(error.name, error.message);
  }
}
