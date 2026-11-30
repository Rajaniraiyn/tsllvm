const requested = ["DE-de", "zz-ZZ", "de-DE", "nds-DE", "en-US-u-nu-arab", "sv-SE-x-example"];
console.log(JSON.stringify(Intl.NumberFormat.supportedLocalesOf(requested)));
console.log(JSON.stringify(Intl.NumberFormat.supportedLocalesOf("fr-XX", 1)));
console.log(JSON.stringify(Intl.NumberFormat.supportedLocalesOf()));

const locales = {
  get length() { console.log("locale length"); return 1; },
  get 0() { console.log("locale entry"); return "de-AT"; },
};
const options = {
  get localeMatcher() {
    console.log("locale matcher");
    return { toString() { console.log("matcher string"); return "lookup"; } };
  },
};
console.log(JSON.stringify(Intl.NumberFormat.supportedLocalesOf(locales, options)));
try {
  Intl.NumberFormat.supportedLocalesOf("not_a_locale", options);
} catch (error) {
  console.log(error.name, error.message);
}
try {
  Intl.NumberFormat.supportedLocalesOf("en", null);
} catch (error) {
  console.log(error.name, error.message);
}
