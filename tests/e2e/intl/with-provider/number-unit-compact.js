console.log(new Intl.NumberFormat("en-US", { notation: "compact" }).format(999500));
console.log(new Intl.NumberFormat("fr-FR", {
  notation: "compact", compactDisplay: "long", maximumFractionDigits: 1,
}).format(1234567));
console.log((12800).toLocaleString("ja-JP", { notation: "compact" }));
console.log(new Intl.NumberFormat("en-US", {
  notation: "compact", style: "percent",
}).format(0.00499));
console.log(new Intl.NumberFormat("en-US", {
  notation: "compact", style: "currency", currency: "USD",
}).format(123456.789));
console.log(new Intl.NumberFormat("en-US", {
  notation: "scientific", style: "currency", currency: "USD",
}).format(123456.789));
console.log(new Intl.NumberFormat("de-DE", {
  style: "unit", unit: "megabyte-per-second", maximumFractionDigits: 1,
}).format(5.55));
console.log(new Intl.NumberFormat("en-US", {
  style: "unit", unit: "meter-per-meter", unitDisplay: "narrow",
}).format(5));
console.log(new Intl.NumberFormat("en-US", {
  style: "unit", unit: "percent-per-second",
}).format(5));
console.log(new Intl.NumberFormat("en-US", {
  style: "unit", unit: "percent-per-second", unitDisplay: "long",
}).format(5));
console.log((5).toLocaleString("en-US", {
  style: "unit", unit: "meter-per-percent",
}));

const compact = new Intl.NumberFormat("en-US", {
  notation: "compact", roundingMode: "halfEven", signDisplay: "always",
});
console.log(compact.format(99500));
