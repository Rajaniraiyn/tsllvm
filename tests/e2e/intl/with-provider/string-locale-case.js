const upper = String.prototype.toLocaleUpperCase;
console.log(upper.length);
console.log(upper.call("i"), upper.call("i", []));
console.log("iı".toLocaleUpperCase("tr-TR"), "iı".toLocaleUpperCase("az-Latn"));
console.log("i\u0307\u0301".toLocaleUpperCase("lt-LT"), "Μάιος".toLocaleUpperCase("el-GR"));
console.log(upper.call(new String("straße"), "en-US"), upper.call("ος", "en-US"));
console.log(upper.call("\ud800i", "tr").charCodeAt(0), upper.call("\ud800i", "tr").charCodeAt(1));

const locales = {
  get length() { console.log("length"); return 3; },
  get 1() { console.log("first"); return "tr"; },
  get 2() { throw "the first locale is sufficient"; },
};
const value = { toString() { console.log("receiver"); return "i"; } };
console.log(upper.call(value, locales));
console.log(upper.call("i", ["tr", "invalid_tag"]));
console.log(upper.call("i", "qaa"));

function error(callback) {
  try { callback(); } catch (failure) { console.log(failure.name, failure.message); }
}
error(() => upper.call(null, locales));
error(() => upper.call("", "invalid_tag"));

String.prototype.toLocaleUpperCase = function () { return "patched"; };
console.log("i".toLocaleUpperCase("tr"), upper.call("i", "tr"));
