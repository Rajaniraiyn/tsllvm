console.log((1.25).toFixed(1), (-1.25).toFixed(1), (2.55).toFixed(1));
console.log((1.005).toFixed(2), (-0.00001).toFixed(2), (-0).toFixed(2));
console.log((1e21).toFixed(100), (1000000000000000128).toFixed(0));
console.log((0.1).toFixed(100));
console.log((9.99).toPrecision(2), (0.0000001).toPrecision(4), (0.000001).toPrecision(4));
console.log((2.5).toPrecision(1), (0).toPrecision(2), (-4.125).toPrecision());
console.log((1.25).toExponential(1), (2000).toExponential(), (0).toExponential());
console.log(Number.MIN_VALUE.toExponential(), Number.MIN_VALUE.toPrecision(100));
console.log(Number.MAX_VALUE.toExponential(100));
console.log(Infinity.toExponential(1000), NaN.toPrecision(1000));
try {
  console.log(Infinity.toFixed(101));
} catch (error) {
  console.log(error.name, error.message);
}
console.log(Number.parseInt === parseInt, Number.parseFloat === parseFloat);
console.log(Number.parseInt("0x10"), Number.parseInt("-0x10", 16), Number.parseInt("0x10", 10));
console.log(Number.parseInt("zy", 36), Number.parseInt("10102", 2), Number.parseFloat(".5e-1things"));
console.log(Object.is(Number.parseInt("-0"), -0), Number.parseFloat(" -Infinity?"));
