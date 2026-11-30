function format(value) {
  return currency.format(value);
}
try {
  format(3);
} catch (error) {
  console.log(error.name);
}
const currency = new Intl.NumberFormat("en-US", { style: "currency", currency: "EUR", currencySign: "accounting" });
const percent = new Intl.NumberFormat("en-US", { style: "percent", minimumFractionDigits: 2 });
console.log(format(-10.25), percent.format(0.25));
console.log(format("9007199254740993.15"), percent.format(1));
console.log(currency.format(9007199254740993n));
