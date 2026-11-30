for (const tag of [
  "und", "zh-TW", "sr-Latn-RS", "az-Arab", "und-Cyrl",
  "en-US-u-ca-gregory", "de-DE-1901-x-hello",
  "sr-Latn-RS-t-de-latn-de-u-hc-h23-x-private", "zz-ZZ",
]) {
  console.log(new Intl.Locale(tag).maximize().toString());
  console.log(new Intl.Locale(tag).minimize().toString());
}

const input = { toString() { console.log("locale string"); return "zh-Hant"; } };
function effect(label) { console.log(label); }
console.log(new Intl.Locale(input).maximize(effect("maximize argument")).toString(effect("string argument")));
try {
  new Intl.Locale("not_a_locale").minimize(effect("unreachable")).toString();
} catch (error) {
  console.log(error.name, error.message);
}
