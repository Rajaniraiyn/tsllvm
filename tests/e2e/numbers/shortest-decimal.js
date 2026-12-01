console.log(5e-324, 1e-7, 1e-6, 1e20, 1e21, -0);

function emit(value) {
  console.log(String(value), value.toExponential(), JSON.stringify(value));
}

let edges = [
  -0, NaN, Infinity, -Infinity,
  Number.MIN_VALUE, 1e-323, 2.225073858507201e-308, 2.2250738585072014e-308,
  9.999999999999997e-7, 1e-6, 1.0000000000000002e-6,
  0.30000000000000004, 1.0000000000000002, 4294967295, 4294967296,
  9007199254740990, 9007199254740991, 9007199254740992,
  1000000000000000128, 999999999999999900000, 1e21, 1.0000000000000001e21,
  Number.MAX_VALUE,
];

for (let i = 0; i < edges.length; ++i) emit(edges[i]);

// Cover every binary64 exponent plus a reproducible nonzero mantissa at
// each exponent. The two views produce exact binary64 bit patterns.
let buffer = new ArrayBuffer(8);
let bits = new DataView(buffer);
let state = 0x12345678;
for (let exponent = 0; exponent < 2047; ++exponent) {
  bits.setUint32(0, exponent << 20);
  bits.setUint32(4, 1);
  emit(bits.getFloat64(0));
  state = (Math.imul(state, 1664525) + 1013904223) >>> 0;
  bits.setUint32(0, (exponent << 20) | (state >>> 12) | (state << 31));
  state = (Math.imul(state, 1664525) + 1013904223) >>> 0;
  bits.setUint32(4, state);
  emit(bits.getFloat64(0));
}
