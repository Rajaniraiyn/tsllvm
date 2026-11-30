console.log(new Intl.NumberFormat("en-US", {
  maximumFractionDigits: 2, maximumSignificantDigits: 2, roundingPriority: "morePrecision",
}).format("4.321"));
console.log(new Intl.NumberFormat("en-US", {
  maximumFractionDigits: 2, maximumSignificantDigits: 2, roundingPriority: "lessPrecision",
}).format("4.321"));
console.log(new Intl.NumberFormat("en-US", {
  minimumFractionDigits: 2, maximumFractionDigits: 2, roundingIncrement: 5,
}).format("1.025"));
console.log(new Intl.NumberFormat("en-US", {
  minimumFractionDigits: 2, maximumFractionDigits: 2, roundingIncrement: 5,
  roundingMode: "halfEven",
}).format("-1.025"));
console.log(new Intl.NumberFormat("de-DE", {
  style: "currency", currency: "EUR", minimumFractionDigits: 2,
  maximumFractionDigits: 2, roundingIncrement: 25,
}).format("1.125"));
console.log((127).toLocaleString("en-US", { maximumFractionDigits: 0, roundingIncrement: 10 }));
console.log(new Intl.PluralRules("en-US", {
  maximumFractionDigits: 2, maximumSignificantDigits: 1, roundingPriority: "lessPrecision",
}).select(1.04));
console.log(new Intl.PluralRules("en-US", {
  maximumFractionDigits: 2, maximumSignificantDigits: 1, roundingPriority: "morePrecision",
}).select(1.04));
console.log(new Intl.PluralRules("en-US", { maximumFractionDigits: 0, roundingIncrement: 2 }).select(1));
