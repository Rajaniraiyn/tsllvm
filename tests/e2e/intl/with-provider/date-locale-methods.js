console.log(new Date(0).toLocaleString());
console.log(new Date(0).toLocaleDateString());
console.log(new Date(0).toLocaleTimeString());
for (const locales of [
  ["zz-ZZ", "de-DE"],
  "ja-JP",
  "ar-EG",
  "en-GB-u-hc-h11",
  "en-GB-u-hc-h12",
  "en-US-u-hc-h23",
  "en-GB-u-hc-h24",
  "ja-JP-u-ca-japanese-nu-fullwide",
  "th-TH-u-nu-thai",
]) {
  console.log(new Date(0).toLocaleString(locales));
  console.log(new Date(0).toLocaleDateString(locales));
  console.log(new Date(0).toLocaleTimeString(locales));
}

function locales() {
  console.log("argument expression");
  return {
    get length() { console.log("locale length"); return 1; },
    get 0() { console.log("locale entry"); return "not_a_locale"; },
  };
}
console.log(new Date(NaN).toLocaleString(locales()));
console.log(new Date(NaN).toLocaleDateString(null));
console.log(new Date(NaN).toLocaleTimeString("not_a_locale"));
try {
  new Date(0).toLocaleTimeString(locales());
} catch (error) {
  console.log(error.name, error.message);
}
