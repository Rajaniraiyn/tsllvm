console.log(JSON.stringify(Intl.DateTimeFormat.supportedLocalesOf(
  ["zh-Hant-TW", "zz-ZZ", "EN-gb-u-ca-japanese", "en-GB-u-ca-japanese", "nds-DE"],
  { localeMatcher: "best fit" },
)));
try {
  Intl.DateTimeFormat.supportedLocalesOf([], { localeMatcher: "invalid" });
} catch (error) {
  console.log(error.name, error.message);
}
