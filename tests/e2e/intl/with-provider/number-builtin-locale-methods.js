function format(value, locales, options) {
  return value.toLocaleString(locales, options);
}

const savedNumber = Number.prototype.toLocaleString;
const savedBigInt = BigInt.prototype.toLocaleString;
console.log(savedNumber.length, savedBigInt.length);
console.log(format(1234567.8915, ["zz", "de-DE"], { maximumFractionDigits: 2 }));
console.log(format(123456789012345678901n, "en-IN"));
console.log(format(-0, "en-US"));
const boxed = new Number(1234.5);
boxed.valueOf = function () { throw "must use the internal Number value"; };
console.log(savedNumber.call(boxed, "fr-FR", { minimumFractionDigits: 2 }));
console.log(savedBigInt.call(Object(100020003000400050006n), "ar-EG"));

function error(operation) {
  try { operation(); } catch (failure) { console.log(failure.name, failure.message); }
}
const locales = { get length() { throw "must brand-check first"; } };
error(() => savedNumber.call(new Proxy(boxed, {}), locales));
error(() => savedBigInt.call(1, locales));
error(() => format(1, "en", { localeMatcher: "invalid" }));
error(() => format(1n, "en", { localeMatcher: "invalid" }));

Number.prototype.toLocaleString = function () { return "patched number"; };
BigInt.prototype.toLocaleString = function () { return "patched bigint"; };
console.log(format(1234, "en-US"), savedNumber.call(1234, "en-US"));
console.log(format(1234n, "en-US"), savedBigInt.call(1234n, "en-US"));
console.log(format({ toLocaleString() { return "own method"; } }, "en-US"));
