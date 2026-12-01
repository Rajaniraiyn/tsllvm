const NumberFormatter = Intl.NumberFormat;
const DateFormatter = Intl.DateTimeFormat;
const originalNumber = NumberFormatter.supportedLocalesOf;
const originalDate = DateFormatter.supportedLocalesOf;

NumberFormatter.supportedLocalesOf = () => ["replacement"];
delete DateFormatter.supportedLocalesOf;

console.log(Intl.NumberFormat.supportedLocalesOf("en-US").join(","));
console.log(Intl.DateTimeFormat.supportedLocalesOf === undefined);
console.log(originalNumber("de-DE").join(","));
console.log(originalDate("de-DE").join(","));
