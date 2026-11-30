import {
  getFloat32, getFloat64, getInt8, getInt16, getInt32, getInt64, getRawPointer,
  getUint8, getUint16, getUint32, getUint64, setFloat32, setFloat64, setInt8,
  setInt16, setInt32, setInt64, setUint8, setUint16, setUint32, setUint64, suffix,
} from "node:ffi";

const buffer = new ArrayBuffer(32);
const pointer = getRawPointer(buffer);
const viewPointer = getRawPointer(new Uint8Array(buffer, 3));
console.log(typeof pointer, viewPointer - pointer, getRawPointer(new ArrayBuffer(0)));
console.log(suffix === "so" || suffix === "dll" || suffix === "dylib");
const roundTrip = (read, write, value) => {
  write(viewPointer, 0, value);
  return read(pointer, 3);
};
console.log(roundTrip(getInt8, setInt8, -128), roundTrip(getUint8, setUint8, 255));
console.log(roundTrip(getInt16, setInt16, -32768), roundTrip(getUint16, setUint16, 65535));
console.log(roundTrip(getInt32, setInt32, -2147483648), roundTrip(getUint32, setUint32, 4294967295));
console.log(roundTrip(getInt64, setInt64, -9223372036854775808n));
console.log(roundTrip(getUint64, setUint64, 18446744073709551615n));
console.log(roundTrip(getInt64, setInt64, -9007199254740991));
console.log(roundTrip(getFloat32, setFloat32, 1.00000001));
console.log(Object.is(roundTrip(getFloat64, setFloat64, -0), -0));
console.log(roundTrip(getFloat64, setFloat64, NaN));

function printError(operation) {
  try {
    operation();
  } catch (error) {
    console.log(error.name, error.code, error.message);
  }
}
printError(() => getInt8(0n));
printError(() => getInt8(-1n));
printError(() => getInt8(0));
printError(() => getInt8(pointer, 0.25));
printError(() => getInt8(pointer, 9007199254740992));
printError(() => getInt16(18446744073709551615n));
printError(() => setInt8(pointer, 0, 128));
printError(() => setUint64(pointer, 0, -1n));
const wide = 18446744073709551617n;
printError(() => setUint64(pointer, 0, wide));
new BigUint64Array(buffer, 8)[0] = wide;
console.log(getUint64(pointer, 8), new BigInt64Array(buffer, 8)[0]);
printError(() => setInt64(pointer, 0, 9007199254740992));
printError(() => setFloat32(pointer, 0, "1"));
buffer.transfer();
printError(() => getRawPointer(buffer));
