for (const [left, right] of [
  ["z", "ä"], ["a", "A"], ["e\u0301", "é"], ["10", "2"],
  ["a\0b", "ab"], ["\uD800", "a"], ["\uDC00", "\uD800"], [null, 20],
]) {
  console.log(new Intl.Collator("en-US").compare(left, right));
}
console.log(Intl.Collator("en-us").compare({ toString() {
  console.log("left");
  return "apple";
} }, { toString() {
  console.log("right");
  return "banana";
} }, console.log("extra")));
console.log(Intl.Collator("en-US").compare());
try {
  Intl.Collator("en-US").compare(Symbol(), { toString() {
    console.log("unexpected coercion");
    return "banana";
  } });
} catch (error) {
  console.log(error.name, error.message);
}
