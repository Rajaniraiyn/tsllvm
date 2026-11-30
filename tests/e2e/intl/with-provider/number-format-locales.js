// difftest: locale C de_DE.UTF-8 ar_EG.UTF-8
for (const locale of [
  "de-DE", "fr-FR", "en-IN", "ar-EG", "ar-EG-u-nu-latn",
  "en-US-u-nu-arab", "de-DE-u-nu-finance", "sr-RS", "zh-TW",
  ["zz-ZZ", "sv-SE"], ["sh-RS", "en-US"], [], undefined,
]) {
  console.log(new Intl.NumberFormat(locale).format("900719925474099312345.1295"));
}
console.log(new Intl.NumberFormat({
  get length() { console.log("locale length"); return 1; },
  get 0() { console.log("locale entry"); return "fr-FR"; },
}).format({ valueOf() { console.log("coerce number"); return 1234.5; } },
      console.log("format argument")));
try {
  new Intl.NumberFormat("invalid_tag").format(console.log("unexpected format argument"));
} catch (error) {
  console.log(error.name, error.message);
}
