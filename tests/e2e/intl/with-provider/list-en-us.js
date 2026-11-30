function* words() {
  yield "native";
  yield "ICU";
}
function* invalid() {
  try {
    yield "valid";
    yield { toString() { console.log("unexpected conversion"); return "x"; } };
  } finally {
    console.log("closed");
  }
}
for (const input of [
  undefined, [], [""], ["first", "second"], ["", "", ""],
  ["one", "two", "three"], ["a\0", "\uD800", "👩🏽‍🚀"], "a🦊b", words(),
  [1], [1n], [null], [undefined], [Symbol()], [{}], [[1, 2]], invalid(),
  null, 2, {},
]) {
  try {
    console.log(JSON.stringify(new Intl.ListFormat("en-US").format(input)));
  } catch (error) {
    console.log(error.name, error.message);
  }
}
console.log(new Intl.ListFormat("en-us").format(words(), console.log("extra")));
