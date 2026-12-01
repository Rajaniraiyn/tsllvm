import { Buffer } from "node:buffer";

const fast = Buffer.allocUnsafe;
const slow = Buffer.allocUnsafeSlow;
console.log(fast.name, fast.length, slow.name, slow.length);
const first = fast(3);
const aligned = fast(2.9, 64);
const nextAligned = fast(1, 64);
const standalone = slow(3);
const padded = slow(3, 128);
const large = fast(32768);
first.set([1, 2, 3]);
aligned.set([4, 5]);
standalone.set([6, 7, 8]);
padded.set([9, 10, 11]);
console.log(Buffer.isBuffer(first), first.buffer === aligned.buffer);
console.log(first.buffer.byteLength, first.byteOffset < aligned.byteOffset);
console.log(nextAligned.byteOffset - aligned.byteOffset);
console.log(first.toString("hex"), aligned.toString("hex"));
console.log(standalone.byteLength, standalone.buffer.byteLength, standalone.toString("hex"));
console.log(padded.byteLength, padded.buffer.byteLength, padded.toString("hex"));
console.log(large.byteLength, large.buffer.byteLength, large.buffer === first.buffer);
console.log(fast(0).buffer.byteLength, slow(0, 128).buffer.byteLength);
console.log(fast(0.5).buffer === first.buffer, slow(0.5).buffer.byteLength);
console.log(new fast(0) instanceof Buffer, new slow(0) instanceof Buffer);

for (const allocate of [fast, slow]) {
  for (const args of [["3"], [NaN], [-1], [2 ** 53], [1, "8"], [1, 2.5], [1, 0], [1, 3], [2 ** 53 - 1, 8]]) {
    try {
      allocate(...args);
    } catch (error) {
      console.log(error.name, error.code, error.message);
    }
  }
}

Buffer.allocUnsafe = () => "patched";
console.log(Buffer.allocUnsafe(1), Buffer.isBuffer(fast(1)));
Buffer.allocUnsafe = fast;
