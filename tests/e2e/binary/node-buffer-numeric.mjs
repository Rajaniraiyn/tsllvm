import { Buffer } from 'node:buffer';

const bytes = Buffer.alloc(48);
console.log(bytes.writeUInt8(251), bytes.writeInt8(-14, 1));
console.log(bytes.writeUInt16LE('4660', 2), bytes.writeInt16BE(-300, 4));
console.log(bytes.writeUInt32BE(0xdeadbeef, 6), bytes.writeInt32LE(-200000, 10));
console.log(bytes.writeUIntLE(0x010203040506, 14, 6), bytes.writeIntBE(-0x08090a, 20, 3));
console.log(bytes.writeUintBE(0x0102030405, 23, 5), bytes.writeIntLE(-0x80, 28, 1));
console.log(bytes.toString('hex', 0, 29));
console.log(bytes.readUInt8(), bytes.readInt8(1), bytes.readUInt16LE(2), bytes.readInt16BE(4));
console.log(bytes.readUInt32BE(6), bytes.readInt32LE(10));
console.log(bytes.readUIntLE(14, 6), bytes.readIntBE(20, 3), bytes.readUintBE(23, 5), bytes.readIntLE(28, 1));
console.log(bytes.readUint32BE === bytes.readUInt32BE, bytes.writeUint8 === bytes.writeUInt8);
console.log(bytes.readInt16BE.name, bytes.readInt16BE.length, bytes.writeInt16BE.name);

const sliced = bytes.subarray(1, 33);
console.log(sliced.writeBigUint64BE(0xfedcba9876543210n));
console.log(sliced.writeBigInt64LE(-0x8000000000000000n, 8));
console.log(sliced.readBigUInt64BE().toString(16), sliced.readBigInt64LE(8).toString());
console.log(sliced.toString('hex', 0, 16));
console.log(sliced.writeFloatBE(1.75, 16), sliced.writeDoubleLE(-0, 20));
console.log(sliced.readFloatBE(16), Object.is(sliced.readDoubleLE(20), -0));
console.log(sliced.writeFloatLE(Infinity, 4), sliced.readFloatLE(4));
sliced.writeDoubleBE(NaN);
console.log(Number.isNaN(sliced.readDoubleBE()), sliced.readFloatLE.name, sliced.writeDoubleBE.name);

const read = Buffer.prototype.readUInt16LE;
console.log(read.call(new Uint8Array([0x34, 0x12]), 0));
console.log(read.call([0x78, 0x56], 0));
const alias = sliced.readUInt8;
sliced.readUInt8 = () => 100;
console.log(sliced.readUInt8(), alias.call(sliced) === sliced[0]);

for (const run of [
  () => bytes.readUIntLE(),
  () => bytes.readUIntBE(0, '4'),
  () => bytes.readIntLE(0, 7),
  () => bytes.readInt16BE(0.5),
  () => bytes.readDoubleLE(-1),
  () => Buffer.alloc(1).readInt32BE(),
  () => bytes.writeUInt32LE(2 ** 32),
  () => bytes.writeIntBE(-(2 ** 45), 0, 5),
  () => bytes.writeBigUInt64BE(2n ** 64n),
  () => bytes.writeBigInt64LE(1),
  () => bytes.writeUInt8(1, '0'),
  () => bytes.readFloatLE(Infinity),
]) {
  try { run(); }
  catch (error) { console.log(error.code, error.message); }
}
