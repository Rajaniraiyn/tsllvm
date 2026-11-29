function transcendentals(x) {
  console.log(
    Math.sin(x), Math.cos(x), Math.tan(x),
    Math.asin(x), Math.acos(x), Math.atan(x), Math.atan2(x, -1),
    Math.sinh(x), Math.cosh(x), Math.tanh(x),
    Math.asinh(x), Math.acosh(x + 1), Math.atanh(x),
    Math.exp(x), Math.expm1(x), Math.log(x), Math.log2(x), Math.log10(x),
    Math.log1p(x), Math.cbrt(x), Math.pow(x, 2.25),
  );
}
transcendentals(0.72654);
transcendentals(12345678901234567890);
transcendentals(-0);
console.log(Math.sin(Infinity), Math.log(-1), Math.exp(-Infinity), Math.sqrt(-Infinity));
console.log(Math.atan2(-0, -0), Math.pow(1, Infinity), Math.pow(-Infinity, 0.5));
console.log(Math.pow(-0, -3), Math.pow(NaN, 0), Math.pow(NaN, NaN));

console.log(Math.round(0.49999999999999994), Math.round(-1.5), Math.round(-0.5));
console.log(Math.round(-0.5000000000000001), Math.round(4503599627370495.5));
console.log(Math.sign(-0), Math.sign(NaN), Math.sign(-Infinity), Math.sign(Infinity));
console.log(Math.fround(1.337), Math.fround(-1e-100), Math.fround(1e40));
console.log(Math.f16round(1.00048828125), Math.f16round(1.0004882812500002));
console.log(Math.f16round(2.9802322387695312e-8), Math.f16round(65520), Math.f16round(-0));
console.log(Math.clz32(0), Math.clz32(-1), Math.clz32(0x100000001), Math.clz32());
console.log(Math.imul(0x7fffffff, 2), Math.imul(0xffffffff, 0xffffffff), Math.imul(Infinity, 42));
console.log(Math.max(), Math.min(), Math.max(-0, 0), Math.min(0, -0));
console.log(Math.max(0, -0), Math.min(-0, 0), Math.min(2, NaN, -Infinity));
console.log(Math.hypot(), Math.hypot(-0), Math.hypot(NaN, Infinity), Math.hypot(NaN, 0));
console.log(Math.hypot(3, 4), Math.hypot(3, 4, 12), Math.hypot(0, 0, 0, 1e-300));
console.log(Math.hypot(1e300, 1e300, 1, 2, 3, 4, 5, 6, 7));
console.log(Math.abs(), Math.floor(), Math.sqrt(), Math.pow(), Math.imul());
