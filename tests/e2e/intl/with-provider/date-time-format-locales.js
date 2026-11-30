const epoch = 0;
for (const locales of [
  undefined,
  "en-GB",
  ["zz-ZZ", "de-DE"],
  "ar-EG",
  "en-US-u-nu-arab",
  "ar-EG-u-nu-invalid",
  "ja-JP-u-ca-japanese",
  "fa-IR-u-ca-gregory",
  "en-GB-u-ca-islamic",
  "en-GB-u-ca-chinese",
  "de-DE-u-ca-missing",
  "th-TH",
]) {
  console.log(new Intl.DateTimeFormat(locales).format(epoch));
}

const localeList = {
  get length() { console.log("locale length"); return 1; },
  get 0() { console.log("locale entry"); return "en-GB"; },
};
function time() {
  console.log("argument expression");
  return { valueOf() { console.log("time number"); return 0; } };
}
console.log(new Intl.DateTimeFormat(localeList).format(time()));

try {
  new Intl.DateTimeFormat(["en-GB", "not_a_locale"]).format(time());
} catch (error) {
  console.log(error.name, error.message);
}
try {
  new Intl.DateTimeFormat(["en-GB"]).format(Infinity);
} catch (error) {
  console.log(error.name, error.message);
}
