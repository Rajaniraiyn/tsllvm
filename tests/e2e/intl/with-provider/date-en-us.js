// difftest: tz UTC America/New_York XXX-10:30
for (const timestamp of [
  0, -1, -0.9, 86400000 - 1, 1710028800000, 1710043200000,
  -12219292800000, -8640000000000000, 8640000000000000,
  null, true, "86400000", Infinity, NaN, 8640000000000001, 1n, Symbol()
]) {
  try {
    console.log(new Intl.DateTimeFormat("en-US").format(timestamp));
  } catch (error) {
    console.log(error.name, error.message);
  }
}
console.log(Intl.DateTimeFormat("en-us").format({
  valueOf() {
    console.log("coerce timestamp");
    return 0;
  }
}, console.log("extra argument")));
