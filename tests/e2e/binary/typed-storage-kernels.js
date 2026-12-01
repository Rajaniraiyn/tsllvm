const clamped = new Uint8ClampedArray(1);
for (const n of [NaN, -Infinity, Infinity, -0, -0.5, 0.49999999999999994,
  0.5, 0.5000000000000001, 1.5, 2.5, 253.5, 254.5, 255.5]) {
  clamped[0] = n;
  console.log(clamped[0]);
}
const bytes = new Uint8ClampedArray(5);
console.log(bytes.fill(2.5, 1, -1) === bytes, bytes.join(","));
const words = new Uint32Array(4);
console.log(words.fill(0x12345678, 1).join(","));
const halves = new Float16Array(4);
halves.fill(-0, 1, 3);
halves[3] = NaN;
console.log(Object.is(halves[1], -0), halves.includes(NaN), halves.indexOf(NaN),
  halves.lastIndexOf(0), halves.includes("0"));

const floats = new Float32Array([0.1, NaN, -0]);
console.log(floats.includes(0.1), floats.includes(Math.fround(0.1)),
  floats.includes(NaN), floats.indexOf(NaN), floats.indexOf(0));
const big = new BigInt64Array([-(2n ** 63n), -1n, 5n, -1n]);
console.log(big.indexOf(-(2n ** 63n)), big.lastIndexOf(-1n, -2),
  big.includes(2n ** 64n + 5n), big.includes(5));
const unsigned = new BigUint64Array(3);
unsigned.fill(2n ** 64n - 1n);
console.log(unsigned.includes(-1n), unsigned.indexOf(2n ** 64n - 1n));

const buffer = new ArrayBuffer(16);
const dv = new DataView(buffer, 1, 12);
for (const little of [true, false]) {
  dv.setUint16(0, 0x1234, little);
  dv.setUint32(2, 0x12345678, little);
  dv.setBigUint64(4, 0x0123456789abcdefn, little);
  console.log(dv.getUint16(0, !little), dv.getUint32(2, !little),
    dv.getBigUint64(4, !little));
}
dv.setFloat32(0, -0, true);
dv.setFloat64(4, NaN);
console.log(Object.is(dv.getFloat32(0, true), -0), Number.isNaN(dv.getFloat64(4)));
try {
  dv.setUint32(10, { valueOf() { console.log("convert before bounds"); return 23; } });
} catch (error) {
  console.log(error.name);
}

const resize = new ArrayBuffer(4, { maxByteLength: 8 });
const tracking = new Uint8Array(resize);
tracking.fill(7);
const shrink = { valueOf() { resize.resize(1); return 0; } };
console.log(tracking.includes(undefined, shrink), tracking.indexOf(7));
resize.resize(4);
console.log(tracking.lastIndexOf(7, shrink));
resize.resize(4);
console.log(tracking.indexOf(undefined, shrink));
resize.resize(4);
const detach = { valueOf() { resize.transfer(); return 0; } };
console.log(tracking.includes(undefined, detach));
