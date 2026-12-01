function locate(haystack, needle, start) {
  console.log(haystack.indexOf(needle, start), haystack.includes(needle, start));
}

locate("z".repeat(1024) + "abababc", "ababc", 0);
locate("aaaaa", "aab", 1);
locate("aaa", "aaaa", 0);
locate("aaa", "aaa", 1);
locate("abc", "bc", 1);
locate("ab", "", Infinity);
locate("", "", -Infinity);
locate("abc", "b", 1.9);
locate("a\0bc\0b", "\0b", 2);
locate("🙂\uDE42\uD83D", "\uDE42", 2);
locate("🙂\uDE42\uD83D", "\uD83D", 1);
locate("x\u0100\u0141", "A", 0);

const needle = { toString() { console.log("needle"); return "bc"; } };
const start = { valueOf() { console.log("start"); return 1; } };
locate("abc", needle, start);
try {
  locate("abc", Symbol("needle"), start);
} catch (error) {
  console.log(error.name);
}

const original = String.prototype.indexOf;
String.prototype.indexOf = function (search, offset) {
  return 10 + original.call(this, search, offset);
};
locate("abc", "bc", 0);
String.prototype.indexOf = original;
