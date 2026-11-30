function argument() {
  console.log("argument");
}

const withOptions = {
  get firstDayOfWeek() { console.log("option"); return 2; },
};
console.log(JSON.stringify(new Intl.Locale("en-GB", withOptions).getWeekInfo(argument())));
console.log(JSON.stringify(new Intl.Locale("ar-AF").getWeekInfo()));
console.log(JSON.stringify(new Intl.Locale("en-u-sd-afabc").getWeekInfo()));
console.log(JSON.stringify(new Intl.Locale("en-US-u-rg-ilzzzz").getWeekInfo()));
console.log(JSON.stringify(new Intl.Locale("en-US-u-rg-hebzzz").getWeekInfo()));
console.log(JSON.stringify(new Intl.Locale("en-US-u-ca-iso8601").getWeekInfo()));
console.log(JSON.stringify(new Intl.Locale("en-US-u-ca-iso8601-fw-fri").getWeekInfo()));
console.log(JSON.stringify(new Intl.Locale("ar").getTextInfo()));
console.log(JSON.stringify(new Intl.Locale("ar-Latn").getTextInfo()));
console.log(JSON.stringify(new Intl.Locale("az-IR").getTextInfo()));
console.log(JSON.stringify(new Intl.Locale("en", { script: "Hebr" }).getTextInfo()));
