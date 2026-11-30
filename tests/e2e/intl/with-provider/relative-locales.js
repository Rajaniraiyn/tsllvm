function format(locales, options, value, unit) {
  return new Intl.RelativeTimeFormat(locales, options).format(value, unit);
}

console.log(format(["lkt", "fr-FR"], { numeric: "auto" }, -1, "days"));
console.log(format("ar-EG-u-nu-latn", undefined, 1234, "days"));
console.log(format("ar-EG-u-nu-latn", { numberingSystem: "arab" }, 1234, "day"));
console.log(format("ar-EG-u-nu-arab", { numberingSystem: "mathsans" }, 1234, "day"));
console.log(format("de-DE", { style: "short" }, 4, "quarters"));
console.log(JSON.stringify(Intl.RelativeTimeFormat.supportedLocalesOf(
  ["lkt", "en-GB-u-nu-arab", "fr-FR", "en-GB-u-nu-arab"],
  { localeMatcher: "lookup" },
)));

const locales = {
  get length() { console.log("length"); return 1; },
  get 0() { console.log("locale"); return "en-GB"; },
};
const options = {
  get localeMatcher() { console.log("matcher"); return "lookup"; },
  get numberingSystem() { console.log("numbering"); return "latn"; },
  get style() { console.log("style"); return "long"; },
  get numeric() { console.log("numeric"); return "auto"; },
};
function amount() { console.log("format argument"); return 0; }
console.log(new Intl.RelativeTimeFormat(locales, options).format(amount(), "day"));
try {
  new Intl.RelativeTimeFormat("en-GB", {
    numberingSystem: "x",
    get style() { console.log("unexpected"); },
  }).format(amount(), "day");
} catch (error) {
  console.log(error.name, error.message);
}
