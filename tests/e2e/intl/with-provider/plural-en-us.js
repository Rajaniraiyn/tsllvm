for (const value of [
  -1, 1, 0, 2, 0.9994, 0.9995, 1.00049, 1.0005, 1.005,
  Infinity, -Infinity, NaN, null, true, " 1 ", 1n, Symbol()
]) {
  try {
    console.log(new Intl.PluralRules("en-US").select(value));
  } catch (error) {
    console.log(error.name, error.message);
  }
}
console.log(new Intl.PluralRules("en-us").select());
console.log(new Intl.PluralRules("en-US").select({
  valueOf() {
    console.log("coerce");
    return -1;
  }
}, console.log("extra")));
