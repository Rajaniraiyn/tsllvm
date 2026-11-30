try {
  new RegExp("\uD800(", "ig");
} catch (error) {
  console.log(error.name, error.message === "Invalid regular expression: /\uD800(/gi: Unterminated group");
}
try {
  RegExp("x", "\uDFFF");
} catch (error) {
  console.log(error.name, error.message === "Invalid flags supplied to RegExp constructor '\uDFFF'");
}
