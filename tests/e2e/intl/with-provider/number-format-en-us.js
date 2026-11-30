const values = [
  1234567.8915, -0, NaN, Infinity, -Infinity, 9007199254740993n,
  "900719925474099312345.1295", "0x20000000000001", " -.01 ",
  "-1e-400", "1e309", "not a number", true, null,
  { valueOf() { console.log("coerce value"); return 12345.125; } }
];
for (const value of values) {
  console.log(new Intl.NumberFormat("en-US").format(value));
}
console.log(Intl.NumberFormat("en-us").format());
