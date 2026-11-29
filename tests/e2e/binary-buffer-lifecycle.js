const buffer = new ArrayBuffer(6, { maxByteLength: 12 });
const bytes = new Uint8Array(buffer);
const fixed = new Uint16Array(buffer, 2, 2);
const view = new DataView(buffer, 2);
bytes.set([10, 20, 30, 40, 50, 60]);
console.log(buffer.byteLength, buffer.maxByteLength, buffer.resizable, view.byteLength);
buffer.resize(3);
console.log(bytes.join(), fixed.length, fixed.byteLength, fixed.byteOffset, view.byteLength);
buffer.resize(8);
console.log(bytes.join(), fixed.length, fixed.byteOffset, view.byteLength);
const iterator = bytes.values();
console.log(iterator.next().value);
const moved = buffer.transfer(9);
console.log(moved.byteLength, moved.maxByteLength, moved.resizable);
console.log(buffer.byteLength, buffer.maxByteLength, buffer.detached, bytes.length);
console.log(new Uint8Array(moved).join());
try {
  iterator.next();
} catch (error) {
  console.log(error.name, error.message);
}
try {
  view.getInt8(0);
} catch (error) {
  console.log(error.name, error.message);
}
console.log(buffer, moved.transferToFixedLength(2).resizable);

const shared = new SharedArrayBuffer(2, { maxByteLength: 6 });
const tracking = new Uint8Array(shared);
const captured = new Uint8Array(shared, 0, 2);
tracking.set([3, 4]);
shared.grow(4);
tracking[2] = 255;
console.log(shared.growable, shared.byteLength, tracking.join(), captured.join());
console.log(shared.slice(1, 3));
