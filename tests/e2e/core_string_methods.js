const sample = "a😀z";
console.log(sample.charAt(0), sample.charAt(99) === "", sample.charCodeAt(1), sample.charCodeAt(2));
console.log(sample.codePointAt(1), sample.codePointAt(2), sample.at(-1), sample.at(-10));
console.log("ababa".indexOf("ba", 2), "ababa".lastIndexOf("ba", NaN), "ababa".lastIndexOf("ba", 2));
console.log("abc".includes("", Infinity), "abc".startsWith("bc", 1), "abc".endsWith("ab", 2));
console.log(sample.slice(-3, -1), "abcdef".substring(4, 1), "abcdef".substr(-3, 2));
console.log("ßﬃ𐐨".toUpperCase(), "İΟΣ ΟΣΑ Σ".toLowerCase());
console.log("ΟΣ\u0301".toLowerCase(), "ΟΣ\u0301Χ".toLowerCase(), "\uD800".toLowerCase());
console.log("\uFEFF  xy\u2029".trim(), "\u2003 z ".trimStart().length, " z ".trimEnd().length);
console.log(String.prototype.trimStart === String.prototype.trimLeft);
console.log("x".padStart(6, "abc"), "x".padEnd(4), "x".padEnd(6, "").length);
console.log("é".repeat(3), "abc".repeat(NaN), "ab".concat(2, null, true));
console.log(String.prototype.slice.call({ toString() { return "abcd"; } }, 1, 3));
const prior = String.prototype.slice;
String.prototype.slice = function () { return "replacement"; };
console.log("hi".slice(0, 1), prior.call("hi", 0, 1));
try {
  "hi".repeat(-1);
} catch (error) {
  console.log(error.name, error.message);
}
