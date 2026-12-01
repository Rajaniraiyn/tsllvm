const saved = String.prototype.localeCompare;
const boxed = new String("ä");
console.log(saved.name, saved.length);
console.log(boxed.localeCompare("z", "sv-SE"));
console.log(saved.call(boxed, "ae", "de-DE-u-co-phonebk", { sensitivity: "base" }));

const trace = [];
const left = { toString() { trace.push("left"); return "10"; } };
const right = { toString() { trace.push("right"); return "2"; } };
const locales = { get length() { trace.push("locales"); return 0; } };
const options = { get numeric() { trace.push("numeric"); return true; } };
console.log(saved.call(left, right, locales, options), trace.join(","));

function error(operation) {
  try { operation(); } catch (failure) { console.log(failure.name, failure.message); }
}
error(() => saved.call(null, { toString() { throw "must validate receiver first"; } }));
error(() => saved.call("a", "b", "en", { localeMatcher: "invalid" }));
console.log(saved.call("a\0x", "a\0y", "en"));

function patch() {
  String.prototype.localeCompare = function () { return 24; };
  return "z";
}
console.log(boxed.localeCompare(patch(), "sv"));
console.log("ä".localeCompare("z", "sv"), saved.call("ä", "z", "sv"));
console.log(({ localeCompare() { return "own"; } }).localeCompare("x"));
