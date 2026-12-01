console.log(typeof Intl, typeof Intl?.NumberFormat);
console.log(typeof globalThis?.Intl?.NumberFormat);
console.log(Intl?.NumberFormat?.("en-US").format(12400.5));
console.log(new (global["Intl"]?.NumberFormat)("de-DE").format(12400.5));
console.log(Intl?.getCanonicalLocales?.(...[["iw", "en-us"]]).join(","));

function local(Intl) {
  return [typeof Intl, Intl?.NumberFormat?.()];
}
console.log(JSON.stringify(local(null)), JSON.stringify(local({
  NumberFormat() { return "shadowed"; },
})));
