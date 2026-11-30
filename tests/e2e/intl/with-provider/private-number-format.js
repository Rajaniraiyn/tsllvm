const english = new Intl.NumberFormat("en-US");
const german = new Intl.NumberFormat({
  get length() { console.log("locale length"); return 1; },
  get 0() { console.log("locale entry"); return "de-DE"; },
});
function display(value) {
  console.log(english.format(value), german.format(value));
}
display(1234567.8915);
display("900719925474099312345.1295");
display(9007199254740993n);
console.log(english.format(), german.format(-0));
try {
  const bad = new Intl.NumberFormat("invalid_tag");
  console.log(bad.format(console.log("unexpected argument")));
} catch (error) {
  console.log(error.name, error.message);
}
