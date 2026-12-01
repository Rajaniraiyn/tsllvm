const encoder = new TextEncoder();
const input = "Aé😀\ud800B\udfff";
console.log(encoder.encoding, encoder.encode().length);
const bytes = encoder.encode(input);
console.log(bytes instanceof Uint8Array, bytes.join(","));
console.log(encoder.encode(null).join(","));
console.log(encoder.encode({ toString() { return "é"; } }).join(","));

for (const capacity of [0, 1, 2, 3, 6, 7, 9, 10, 14]) {
  const storage = new Uint8Array(17).fill(42);
  const dest = new Uint8Array(storage.buffer, 1, capacity);
  const { read, written } = encoder.encodeInto(input, dest);
  console.log(capacity, read, written, storage.join(","));
}

const backing = new ArrayBuffer(4);
const detached = new Uint8Array(backing);
backing.transfer();
const result = encoder.encodeInto("x", detached);
console.log(result.read, result.written);

try {
  encoder.encodeInto(123, new Uint8Array(4));
} catch (error) {
  console.log(error instanceof TypeError, String(error.code), String(error.message));
}
try {
  encoder.encodeInto("x", new Uint8ClampedArray(4));
} catch (error) {
  console.log(error instanceof TypeError, String(error.code), String(error.message));
}
try {
  TextEncoder.prototype.encode.call({}, "x");
} catch (error) {
  console.log(error instanceof TypeError, String(error.message));
}

const original = encoder.encode;
TextEncoder.prototype.encode = function () { return original.call(this, "wrapped"); };
console.log(encoder.encode().join(","));
console.log(original.call(encoder, "original").join(","));
