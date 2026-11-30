// difftest: locale C.UTF-8 ja_JP.UTF-8
const a = "e\u0301\u0315\u0300\u0000\ud800\uac01\u212b\ufb03\u{2f800}";
for (const form of ["NFC", "NFD", "NFKC", "NFKD"]) {
  console.log(JSON.stringify(a.normalize(form)));
}
console.log(a.normalize() === a.normalize("NFC"));
console.log("\u1100\u1161\u11a8".normalize(), "\u0301\u0316a\u0344".normalize());

const saved = String.prototype.normalize;
const instance = {
  toString() {
    console.log("receiver coerced");
    return "\u212b";
  }
};
const form = {
  toString() {
    console.log("form coerced");
    return "NFD";
  }
};
console.log(saved.call(instance, form));
console.log(saved.name, saved.length, Object.getOwnPropertyDescriptor(String.prototype, "normalize").enumerable);
String.prototype.normalize = function () { return "replacement"; };
console.log(a.normalize(), saved.call("e\u0301"));
String.prototype.normalize = saved;

try {
  saved.call(null, form);
} catch (error) {
  console.log(error.name, error.message);
}
try {
  "ascii".normalize("nfc");
} catch (error) {
  console.log(error.name, error.message);
}
