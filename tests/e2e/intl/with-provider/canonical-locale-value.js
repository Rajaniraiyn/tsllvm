const canonical = Intl.getCanonicalLocales;
const alias = Intl["getCanonicalLocales"];
console.log(canonical === alias, canonical.name, canonical.length, canonical.prototype);
console.log(canonical.toString());
console.log(canonical(["en-us", "SH-rs", "sr-Latn-RS"]));
console.log(canonical.call(null, "de-de"));
console.log(canonical.apply(null, [["fr-ca", "hy-SU"]]));
canonical.tag = "same function";
console.log(alias.tag, alias());
console.log(Intl["getCanonicalLocales"]("no-BOKMAL"));
try {
  new canonical();
} catch (error) {
  console.log(error.name);
}
