function extrema(a, b) {
  console.log(Object.is(Math.max(a, b), -0), Object.is(Math.min(a, b), -0));
  console.log(Math.max(a, b), Math.min(a, b));
}

extrema(0, -0);
extrema(-0, 0);
extrema(NaN, 1);
extrema(1, NaN);
console.log(Math.max(), Math.min());

const first = { valueOf() { console.log("coerce first"); return NaN; } };
const second = { valueOf() { console.log("coerce second"); return 1; } };
extrema(first, second);
try {
  Math.min(first, Symbol("abrupt"), second);
} catch (error) {
  console.log(error.name);
}

function unary(x) {
  const rounded = Math.round(x);
  const sign = Math.sign(x);
  const single = Math.fround(x);
  console.log(rounded, Object.is(rounded, -0), sign, Object.is(sign, -0),
    single, Object.is(single, -0), Math.clz32(x));
}

for (const x of [0.49999999999999994, -0.5000000000000001, -0.5, -0.4,
  2 ** 52 - 0.5, -(2 ** 52) + 0.5, Infinity, -Infinity, NaN, 0, -0,
  1e-46, -1e-46, 2 ** 32, 1 + 2 ** -24, 1 + 3 * 2 ** -24]) {
  unary(x);
}

function multiply(a, b) {
  return Math.imul(a, b);
}
console.log(multiply(0xffffffff, 5), multiply(2 ** 32, 5), multiply(first, second));

function words(x) {
  console.log(x | 0, x >>> 0);
}
for (const x of [2 ** 31, -(2 ** 31), 2 ** 32, -(2 ** 32), 2 ** 53 + 2,
  -(2 ** 53 + 2), 2 ** 63 - 1024, -(2 ** 63) + 1024, 2 ** 63, -(2 ** 63),
  2 ** 63 + 2048, -(2 ** 63) - 2048, 2 ** 84, 1e300, Infinity, -Infinity,
  NaN, -0, -0.9]) {
  words(x);
}

const max = Math.max, min = Math.min, round = Math.round, sign = Math.sign;
const fround = Math.fround, clz32 = Math.clz32, imul = Math.imul;
Math.max = (a, b) => max(a, b) + 100;
Math.min = (a, b) => min(a, b) - 100;
Math.round = x => round(x) + 100;
Math.sign = x => sign(x) + 100;
Math.fround = x => fround(x) + 100;
Math.clz32 = x => clz32(x) + 100;
Math.imul = (a, b) => imul(a, b) + 100;
extrema(2, 3);
unary(0.6);
console.log(multiply(0xffffffff, 5));
