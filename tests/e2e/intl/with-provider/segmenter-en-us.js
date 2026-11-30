for (const [input, index] of [
  ["a\u0301b", 1], ["x👩🏽‍🚀y", 3], ["x🇮🇳y", 2], ["\r\nA", 1],
  ["क्‍ष", 2], ["\u1100\u1161\u11A8", 1], ["\uD800\0b", 1],
  ["abc", -0.9], ["abc", -1], ["abc", 3], ["abc", Infinity],
  ["abc", NaN], ["abc", "2.8"], ["", 0], [undefined, undefined],
  [Symbol(), 0], ["abc", 1n],
]) {
  try {
    const item = new Intl.Segmenter("en-US").segment(input).containing(index);
    console.log(JSON.stringify(item));
  } catch (error) {
    console.log(error.name, error.message);
  }
}
const item = new Intl.Segmenter("en-us").segment({
  toString() { console.log("coerce input"); return "abc"; }
}, console.log("extra segment argument")).containing({
  valueOf() { console.log("coerce index"); return 1; }
}, console.log("extra containing argument"));
console.log(JSON.stringify(item));
