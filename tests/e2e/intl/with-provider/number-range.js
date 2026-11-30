console.log(new Intl.NumberFormat("en-US").formatRange(9007199254740993n, "9007199254740994.25"));
console.log(new Intl.NumberFormat("en-US", { maximumFractionDigits: 2 }).formatRange(1.005, "1.00500000000000000001"));
console.log(JSON.stringify(new Intl.NumberFormat("en-US").formatRangeToParts(0, -0)));
console.log(JSON.stringify(new Intl.NumberFormat("en-US", {
  style: "currency", currency: "USD",
}).formatRangeToParts(12, 15)));
console.log(new Intl.NumberFormat("en-US").formatRange(Infinity, "1000000000000000000"));
console.log(new Intl.NumberFormat("ar-EG", { numberingSystem: "latn" }).formatRange(-12.2, 23.21));
const steps = [];
const start = { valueOf() { steps.push("start"); return NaN; } };
const end = { valueOf() { steps.push("end"); return 1; } };
try {
  new Intl.NumberFormat("en-US").formatRange(start, undefined);
} catch (error) {
  console.log(error.name, error.message, steps.join(","));
}
try {
  new Intl.NumberFormat("en-US").formatRangeToParts(start, end);
} catch (error) {
  console.log(error.name, error.message, steps.join(","));
}
