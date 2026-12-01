const NumberFormat = globalThis.Intl.NumberFormat;
console.log(NumberFormat === global["Intl"]["NumberFormat"]);
console.log(new globalThis.Intl.NumberFormat("de-DE").format(1234.5));
console.log(global["Intl"].getCanonicalLocales(["iw", "he"]).join(","));
console.log(globalThis.Intl.NumberFormat("en-US").format(1234.5));

function local(globalThis) {
  return globalThis.Intl.NumberFormat();
}
console.log(local({ Intl: { NumberFormat() { return "shadowed"; } } }));
