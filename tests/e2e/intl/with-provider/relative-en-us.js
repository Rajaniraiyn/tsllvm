for (const [value, unit] of [
  [-0, "days"], [0, "day"], [-1, "second"], [2, "minutes"],
  [3, "hours"], [4, "week"], [-5, "months"], [6, "quarter"],
  [1.5, "years"], [0.0005, "day"], [1234.5, "day"],
  [1.7976931348623157e308, "day"], [Infinity, "wrong"], [NaN, Symbol()],
  [0, "day\0"], [0, "DAYS"], [0, undefined], [1n, "year"]
]) {
  try {
    console.log(new Intl.RelativeTimeFormat("en-US").format(value, unit));
  } catch (error) {
    console.log(error.name, JSON.stringify(error.message));
  }
}
console.log(new Intl.RelativeTimeFormat("en-us").format(
  { valueOf() { console.log("coerce value"); return -1; } },
  { toString() { console.log("coerce unit"); return "day"; } },
  console.log("extra")
));
