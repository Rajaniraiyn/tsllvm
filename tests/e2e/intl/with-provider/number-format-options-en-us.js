for (const value of [0, -0, -1.235, 1234567.899, NaN, Infinity, -Infinity,
  9007199254740993n, "900719925474099312345.1295"]) {
  console.log(new Intl.NumberFormat("en-US", { style: "percent" }).format(value));
  console.log(new Intl.NumberFormat("en-US", { style: "currency", currency: "usd" }).format(value));
  console.log(Intl.NumberFormat("en-us", {
    style: "currency", currency: "JPY", currencyDisplay: "narrowSymbol"
  }).format(value));
  console.log(new Intl.NumberFormat("en-US", {
    style: "currency", currency: "KWD", currencyDisplay: "code"
  }).format(value));
  console.log(new Intl.NumberFormat("en-US", {
    style: "currency", currency: "CHF", currencySign: "accounting"
  }).format(value));
  console.log(new Intl.NumberFormat("en-US", {
    style: "currency", currency: "USD", currencyDisplay: "name"
  }).format(value));
}
console.log(new Intl.NumberFormat("en-US", { style: "decimal" }).format(12.34567));
