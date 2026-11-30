const tag = {
  toString() { console.log("tag"); return "iw-u-co-emoji-nu-latn"; },
};
const options = {
  get language() { console.log("language"); return "sr"; },
  get script() { console.log("script"); return "latn"; },
  get region() { console.log("region"); return "rs"; },
  get calendar() { console.log("calendar"); return "islamicc"; },
  get collation() { console.log("collation"); return "phonebk"; },
  get firstDayOfWeek() { console.log("firstDayOfWeek"); return 7; },
  get hourCycle() { console.log("hourCycle"); return "h23"; },
  get caseFirst() { console.log("caseFirst"); return "upper"; },
  get numeric() { console.log("numeric"); return "false"; },
  get numberingSystem() { console.log("numberingSystem"); return "arab"; },
};
console.log(new Intl.Locale(tag, options).toString());
console.log(new Intl.Locale("zh-u-kn", { script: "Hant", numeric: false }).numeric);
console.log(new Intl.Locale("iw", { region: "GB" }).baseName);
console.log(new Intl.Locale("und", { language: "zh", region: "HK", calendar: "chinese" }).maximize().toString());
console.log(new Intl.Locale("sr-RS", 3).toString());

try {
  new Intl.Locale("bad_tag", null).toString();
} catch (error) {
  console.log(error.name, error.message);
}
try {
  new Intl.Locale("en", { language: "a", get script() { console.log("unexpected"); } }).toString();
} catch (error) {
  console.log(error.name, error.message);
}
try {
  new Intl.Locale("en", { calendar: "gregorian", get collation() { console.log("after calendar"); } }).toString();
} catch (error) {
  console.log(error.name, error.message);
}
try {
  new Intl.Locale("en", { hourCycle: "h01" }).toString();
} catch (error) {
  console.log(error.name, error.message);
}
