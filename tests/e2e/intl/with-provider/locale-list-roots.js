function remember() {
  Intl.getCanonicalLocales.marker = "same function";
}
remember();
let total = 0;
for (let i = 0; i < 50000; i++) {
  const temporary = { value: i };
  total += temporary.value;
}
console.log(total, Intl.getCanonicalLocales.marker);
const saved = Intl.getCanonicalLocales;
console.log(saved === Intl.getCanonicalLocales, saved(["EN-us", "en-US", "de-de"]).join(" "));

const list = {
  get length() { return 3; },
  get 0() { return "en-us"; },
  get 1() {
    console.log(saved("FR-fr").join(" "));
    return "de-de";
  },
  get 2() { return "en-US"; },
};
console.log(saved(list).join(" "));
try {
  saved(["en", "not_a_locale"]);
} catch (error) {
  console.log(error.name, error.message);
}
