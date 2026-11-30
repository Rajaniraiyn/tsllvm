const trace = [];
const options = {
  get localeMatcher() { trace.push("matcher"); return "lookup"; },
  get numberingSystem() { trace.push("system"); return "arab"; },
  get style() { trace.push("style"); return "currency"; },
  get currency() { trace.push("currency"); return "gbp"; },
  get minimumFractionDigits() {
    trace.push("min");
    return { valueOf() { trace.push("coerce min"); return 2; } };
  },
  get maximumFractionDigits() { trace.push("max"); return 2; },
  get roundingIncrement() { trace.push("increment"); return 5; },
  get trailingZeroDisplay() { trace.push("zeroes"); return "auto"; },
  get useGrouping() { trace.push("group"); return "always"; },
};
function input() {
  trace.push("argument");
  return "9007199254740993.025";
}
console.log(new Intl.NumberFormat(["zxx", "en-GB"], options).format(input()));
console.log(trace.join(","));
const units = { style: "unit", unit: "meter-per-second", unitDisplay: "long" };
console.log(JSON.stringify(new Intl.NumberFormat("en-US", units).formatToParts(2)));
const money = { style: "currency", currency: "JPY", roundingIncrement: 5 };
console.log(new Intl.NumberFormat("ja-JP", money).format("151.5"));
const precision = { maximumFractionDigits: "0", useGrouping: false };
console.log((1234.5).toLocaleString("en-US", precision));
console.log((1234567890123456789n).toLocaleString("en-US", precision));
try {
  new Intl.NumberFormat("en-US", { roundingIncrement: 3 }).format(input());
} catch (error) {
  console.log(error.name, error.message);
}
try {
  (1).toLocaleString("en-US", { notation: "invalid" });
} catch (error) {
  console.log(error.name, error.message);
}
console.log(trace.join(","));
