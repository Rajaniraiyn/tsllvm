const locales = ["zz-ZZ", "de-DE"];
console.log(new Intl.NumberFormat(locales, { style: "currency", currency: "EUR" }).format(1234567.89));
console.log(Intl.NumberFormat("ar-EG", { style: "percent", minimumFractionDigits: 2 }).format(0.12345));
console.log(new Intl.NumberFormat("en-US-u-nu-arab", {
  useGrouping: false, maximumFractionDigits: 1, signDisplay: "always",
}).format(1234.56));
console.log((12345.678).toLocaleString("de-DE", { maximumFractionDigits: 2 }));
console.log(900719925474099267n.toLocaleString("en-IN", { useGrouping: true }));
console.log((-0).toLocaleString("en-US", { signDisplay: "never" }));

const localeList = {
  get length() { console.log("locale length"); return 1; },
  get 0() { console.log("locale entry"); return "fr-FR"; },
};
const formatter = new Intl.NumberFormat(localeList, {
  style: "currency", currency: "EUR", currencyDisplay: "name",
});
function report(value) {
  console.log(formatter.format(value));
}
report("1.20");
report(900719925474099267n);
