console.log(JSON.stringify(new Intl.NumberFormat("en-US").formatToParts("0x20000000000001")));
console.log(JSON.stringify(new Intl.NumberFormat("en-US").formatToParts(NaN)));
console.log(JSON.stringify(new Intl.NumberFormat("en-US").formatToParts(-Infinity)));
console.log(JSON.stringify(new Intl.NumberFormat("en-US").formatToParts(-0)));
console.log(JSON.stringify(new Intl.NumberFormat("en-US", {
  style: "unit", unit: "percent",
}).formatToParts(5)));
console.log(JSON.stringify(new Intl.NumberFormat("en-US", {
  notation: "scientific", signDisplay: "always", maximumFractionDigits: 2,
}).formatToParts(0.00012345)));
console.log(JSON.stringify(new Intl.NumberFormat("ja-JP", {
  notation: "compact",
}).formatToParts(12800)));
console.log(JSON.stringify(new Intl.NumberFormat("ar-EG-u-nu-mathsans", {
  minimumFractionDigits: 2, maximumFractionDigits: 2,
}).formatToParts("-9007199254740993.25")));

const formatter = new Intl.NumberFormat(["zz", "de-DE"], {
  style: "currency", currency: "EUR",
});
console.log(formatter.format(1234.5));
console.log(JSON.stringify(formatter.formatToParts(1234.5)));
