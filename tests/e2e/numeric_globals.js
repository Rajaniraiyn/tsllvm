console.log(parseInt === Number.parseInt, parseFloat === Number.parseFloat);
console.log(Number.EPSILON, Number.MAX_SAFE_INTEGER, Number.MIN_SAFE_INTEGER);
console.log(Number.MIN_VALUE, Number.MAX_VALUE, Number.NaN, Number.POSITIVE_INFINITY, Number.NEGATIVE_INFINITY);
const epsilon = Object.getOwnPropertyDescriptor(Number, "EPSILON");
console.log(epsilon.writable, epsilon.enumerable, epsilon.configurable);
console.log(Number.isInteger(-0), Number.isInteger("1"), Number.isInteger(Infinity));
console.log(Number.isSafeInteger(9007199254740991), Number.isSafeInteger(9007199254740992));
console.log(Number.isFinite(null), Number.isNaN("NaN"), Number.isNaN(NaN));
console.log(Number.isInteger(1n), Number.isFinite(1n), Number.isNaN(1n), Number.isSafeInteger(1n));
try {
  isFinite(1n);
} catch (error) {
  console.log(error.name);
}
console.log(isFinite === globalThis.isFinite, isNaN === globalThis.isNaN);
console.log(isFinite(null), isFinite("2"), isFinite("Infinity"), isFinite());
console.log(isNaN("string"), isNaN(null), isNaN(undefined), isNaN());
console.log(Number.parseInt(" -0x10tail"), Number.parseFloat("  -4.25tail"));
console.log(Number.parseInt("-0", 10), Number.parseFloat("-0"));
try {
  isNaN(Symbol("x"));
} catch (error) {
  console.log(error.name);
}
let coerced = 0;
const value = { valueOf() { coerced++; return 5; } };
console.log(Number.isFinite(value), Number.isNaN(value), coerced);
console.log(isFinite(value), isNaN(value), coerced);
const parse = parseInt;
Number.parseInt = () => 7;
console.log(parseInt === parse, Number.parseInt("10"), parseInt("10"));
