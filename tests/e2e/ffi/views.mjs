import { getRawPointer, toArrayBuffer, toString } from "node:ffi";

const bytes = new Uint8Array([0xc3, 0xa9, 0xf0, 0x9f, 0x99, 0x82, 0, 42]);
const pointer = getRawPointer(bytes);
console.log(JSON.stringify(toString(pointer)), toString(0n));
const invalid = new Uint8Array([0xe2, 0x82, 0x41, 0xed, 0xa0, 0x80, 0]);
console.log(JSON.stringify(toString(getRawPointer(invalid))));

const snapshot = new Uint8Array(toArrayBuffer(pointer, bytes.length));
const borrowed = toArrayBuffer(pointer, bytes.length, false);
const view = new Uint8Array(borrowed);
console.log(getRawPointer(borrowed) === pointer, view[7]);
view[7] = 99;
console.log(bytes[7], snapshot[7]);
const moved = borrowed.transfer();
console.log(borrowed.detached, getRawPointer(moved) === pointer);
const grown = new Uint8Array(moved.transfer(9));
grown[7] = 13;
console.log(moved.detached, grown[7], grown[8], bytes[7]);
console.log(toArrayBuffer(0n, 0).byteLength, getRawPointer(toArrayBuffer(pointer, 0, false)) === pointer);

function report(operation) {
  try {
    operation();
  } catch (error) {
    console.log(error.name, error.code, error.message);
  }
}
report(() => toArrayBuffer(0n, 1));
report(() => toArrayBuffer(pointer, 1.5));
report(() => toArrayBuffer(pointer, 1, 0));
report(() => toArrayBuffer(18446744073709551615n, 2));
report(() => toString(-1n));
