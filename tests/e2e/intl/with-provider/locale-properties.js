console.log(new Intl.Locale("sh-RS").baseName);
console.log(new Intl.Locale("und-u-va-posix").baseName);
console.log(new Intl.Locale("und-u-kn").language);
console.log(new Intl.Locale("sr-Latn-419").script);
console.log(new Intl.Locale("sr-Latn-419").region);
console.log(new Intl.Locale("en-u-ca-islamicc").calendar);
console.log(new Intl.Locale("en-u-kf-no").caseFirst === "");
console.log(new Intl.Locale("en-u-kf-false").caseFirst);
console.log(new Intl.Locale("en-u-co-phonebk")["collation"]);
console.log(new Intl.Locale("en-u-fw-mon").firstDayOfWeek);
console.log(new Intl.Locale("en-u-hc-h23").hourCycle);
console.log(new Intl.Locale("en-u-kn-yes").numeric);
console.log(new Intl.Locale("en-u-kn-foo").numeric);
console.log(new Intl.Locale("en-u-kn-false").numeric);
console.log(new Intl.Locale("en-u-nu-arab").numberingSystem);
console.log(new Intl.Locale("en-x-u-nu-arab").numberingSystem);
console.log(new Intl.Locale({ toString() { return "sv-FI"; } }).region);
try {
  console.log(new Intl.Locale("en--US").baseName);
} catch (error) {
  console.log(error.name, error.message);
}
