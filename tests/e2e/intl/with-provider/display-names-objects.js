const DisplayNames = Intl.DisplayNames;
const original = DisplayNames.prototype.of;
class RegionNames extends DisplayNames {}
const region = new RegionNames("zh-TW-u-ca-gregory", { type: "region", languageDisplay: "standard" });
const lang = new DisplayNames("fr-CA", { type: "language", languageDisplay: "standard", style: "short" });
const options = region.resolvedOptions();
options.locale = "changed";
console.log(region instanceof RegionNames, DisplayNames === Intl.DisplayNames, DisplayNames.length);
console.log(JSON.stringify(region.resolvedOptions()), region.of("US"));
console.log(JSON.stringify(lang.resolvedOptions()), lang.of("en-GB"));
console.log(Object.prototype.toString.call(region));

function error(callback) {
  try { callback(); } catch (failure) { console.log(failure.name, failure.message); }
}
error(() => DisplayNames("fr", { type: "region" }));
error(() => new DisplayNames("fr", null));
error(() => original.call(new Proxy(region, {}), { toString() { throw "must not read code"; } }));
error(() => original.call(region, "US\u0000"));

DisplayNames.prototype.of = function () { return "patched"; };
console.log(new Intl.DisplayNames("fr", { type: "region" }).of("US"));
console.log(original.call(region, "CA"));
DisplayNames.supportedLocalesOf = function () { return ["patched"]; };
console.log(JSON.stringify(Intl.DisplayNames.supportedLocalesOf(["fr"])));
