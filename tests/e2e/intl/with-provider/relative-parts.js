function localizedParts(locales, options, value, unit) {
  return new Intl.RelativeTimeFormat(locales, options).formatToParts(value, unit);
}

console.log(JSON.stringify(new Intl.RelativeTimeFormat("en-US").formatToParts(-1234567.89, "days")));
console.log(JSON.stringify(new Intl.RelativeTimeFormat("en-US", { numeric: "auto" }).formatToParts(-1, "day")));
console.log(JSON.stringify(localizedParts("hi-IN", { style: "short" }, 12345678.9, "years")));
console.log(JSON.stringify(localizedParts("ar-EG-u-nu-arab", undefined, -12345.6, "hours")));
console.log(JSON.stringify(localizedParts("de-DE", { numeric: "auto" }, 0, "week")));
console.log(JSON.stringify(localizedParts("en-US-u-nu-mathsans", undefined, 1234.25, "seconds")));

try {
  new Intl.RelativeTimeFormat("en-US").formatToParts(Infinity, {
    toString() { console.log("unit coercion"); return "year"; },
  });
} catch (error) {
  console.log(error.name, error.message);
}
try {
  localizedParts("en-GB", {}, 2, "bogus");
} catch (error) {
  console.log(error.name, error.message);
}
