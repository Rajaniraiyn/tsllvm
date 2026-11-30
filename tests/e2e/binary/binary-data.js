const buffer = new ArrayBuffer(16);
const view = new DataView(buffer);
view.setUint32(0, 0x01020304);
view.setInt16(4, -1234, true);
view.setFloat16(6, 1.5);
console.log(view.getUint32(0).toString(16), view.getUint32(0, true).toString(16));
console.log(view.getInt16(4, true), view.getFloat16(6));
console.log(buffer.slice(0, 8));
console.log(new Float64Array([1, 2, 3]));

const raw = new Uint8Array(buffer);
const floats = new Float64Array(buffer);
// Supply two NaN payloads using an overlapping view. The first resembles an
// object tag in the NaN-box encoding and the second is a signaling NaN.
view.setUint32(0, 0x12345678, true);
view.setUint32(4, 0xfffe0000, true);
view.setUint32(8, 1, true);
view.setUint32(12, 0x7ff00000, true);
console.log(Number.isNaN(floats[0]), Number.isNaN(floats[1]));
console.log(Number.isNaN(view.getFloat64(0, true)), typeof floats[0]);
console.log(ArrayBuffer.isView(view), ArrayBuffer.isView(raw), ArrayBuffer.isView(buffer));

const integerKinds = [Int8Array, Uint8Array, Int16Array, Uint16Array, Int32Array, Uint32Array];
for (const C of integerKinds) {
  const a = new C([-1, 128, 65535, 4294967297, NaN]);
  console.log(C.name, C.BYTES_PER_ELEMENT, a.join(","));
  const width = Object.getOwnPropertyDescriptor(C.prototype, "BYTES_PER_ELEMENT");
  console.log(a.constructor === C, width.value, width.writable, width.enumerable, width.configurable);
}
console.log(new Uint8ClampedArray([-1, 1.5, 2.5, 300, NaN]).join());
console.log(new Float16Array([1.00048828125, 1.0004882812500002, 0.000000059604644775390625]));
console.log(new Float32Array([-0, Infinity, NaN]));

const a = new Uint8Array([4, 7]);
for (const key of ["0", "-0", "01", "2", "-1", "1.5", "NaN", "Infinity", "1e+21"]) {
  a[key] = 12;
  console.log(key, a[key], key in a, Object.hasOwn(a, key));
}
Object.defineProperty(a, "0", { value: 33 });
const descriptor = Object.getOwnPropertyDescriptor(a, "0");
console.log(descriptor.value, descriptor.writable, descriptor.configurable, Object.keys(a).join());
try {
  Object.defineProperty(a, "2", { value: 7 });
} catch (error) {
  console.log(error.name, error.message);
}
let coerced = 0;
a[50] = { valueOf() { coerced++; return 1; } };
console.log(coerced, a[50], a[-0]);

const derived = Object.create(a);
derived[0] = 22;
derived[5] = 99;
console.log(derived[0], a[0], derived[5], Object.hasOwn(derived, 5));
try {
  new Uint32Array(buffer, 3);
} catch (error) {
  console.log(error.name, error.message);
}
try {
  new DataView(buffer, 18);
} catch (error) {
  console.log(error.name, error.message);
}
try {
  Float64Array(2);
} catch (error) {
  console.log(error.name, error.message);
}

const kept = new DataView(floats.with(1, 0).buffer);
const sortedSingle = new DataView(floats.subarray(0, 1).toSorted(() => 0).buffer);
const sortedBoth = new DataView(floats.toSorted(() => 0).buffer);
console.log(kept.getUint32(4, true).toString(16), sortedSingle.getUint32(4, true).toString(16));
console.log(sortedBoth.getUint32(4, true).toString(16), sortedBoth.getUint32(12, true).toString(16));
