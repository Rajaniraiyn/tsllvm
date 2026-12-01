const locales = {
  get length() { console.log("locale length"); return 2; },
  get 0() { console.log("unsupported"); return "zz-ZZ"; },
  get 1() { console.log("requested"); return "fr-CA-u-nu-latn"; },
};
const options = {
  get localeMatcher() { console.log("localeMatcher"); return "lookup"; },
  get style() { console.log("style"); return "short"; },
  get type() { console.log("type"); return "currency"; },
  get fallback() { console.log("fallback"); return "none"; },
  get languageDisplay() { console.log("languageDisplay"); return "standard"; },
};
function code() {
  console.log("argument");
  return { toString() { console.log("code"); return "usd"; } };
}
console.log(new Intl.DisplayNames(locales, options).of(code()));

let locale = "es-MX";
console.log(new Intl.DisplayNames(locale, { type: "language" }).of("en-GB"));
locale = "zh-TW";
console.log(new Intl.DisplayNames(locale, { type: "region" }).of("US"));
console.log(new Intl.DisplayNames(locale, { type: "dateTimeField" }).of("month"));
console.log(new Intl.DisplayNames("ar", { type: "calendar" }).of("persian"));
console.log(new Intl.DisplayNames("ff-Adlm-SN", { type: "script" }).of("Latn"));
console.log(new Intl.DisplayNames("fr", { type: "currency", fallback: "none" }).of("XYZ"));
console.log(JSON.stringify(Intl.DisplayNames.supportedLocalesOf(["es-MX-u-ca-gregory", "zz", "ff-Adlm"])));
