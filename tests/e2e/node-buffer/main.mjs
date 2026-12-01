import mod, { Buffer as Bytes } from 'node:buffer';
import { Buffer as Bare } from 'buffer';
import { syncBuiltinESMExports } from 'node:module';

console.log(Bytes === Buffer, Bare === Bytes, mod.Buffer === Bytes);
console.log(Object.getPrototypeOf(Bytes) === Uint8Array);
console.log(Object.getPrototypeOf(Bytes.prototype) === Uint8Array.prototype);
const previous = Bytes;
mod.Buffer = Uint8Array;
console.log(Bytes === previous, Buffer === previous);
syncBuiltinESMExports();
console.log(Bytes === Uint8Array, Buffer === previous);
mod.Buffer = previous;
syncBuiltinESMExports();

const a = Bytes.from('é 😀 \ud800');
console.log(a instanceof Bytes, a instanceof Uint8Array, Bytes.isBuffer(a));
console.log(a.toString('hex'), a.toString(), Bytes.byteLength('é 😀 \ud800'));
console.log(Bytes.from('☃😀\ud800', 'utf-16le').toString('hex'));
console.log(Bytes.from('6100ff', 'hex').toString('utf16le'));
console.log(Bytes.from('é☃😀', 'latin1').toString('hex'));
console.log(Bytes.from('ffe9', 'hex').toString('ascii'));
console.log(Bytes.from('fFe1xxab3', 'hex').toString('hex'));
const base64 = Bytes.from('a GVs!bG8=ignored', 'base64url');
console.log(base64.toString(), base64.toString('base64'), base64.toString('base64url'));
console.log(Bytes.from('/w-_', 'BASE64').toString('hex'));
console.log(Bytes.from([0xe1, 0x80, 0x41, 0xff]).toString());
console.log(Bytes.isEncoding('Utf-8'), Bytes.isEncoding('ucs-2'), Bytes.isEncoding('utf32'));

const copied = Bytes.from({length: 3, 0: -1, 1: 258, 2: 3, *[Symbol.iterator]() { yield 9; }});
const part = copied.slice(-2);
part[1] = 9;
console.log(copied.toString('hex'), part.buffer === copied.buffer, part.byteOffset - copied.byteOffset);
console.log(Bytes.from(new Uint16Array([257, 511])).toString('hex'));
console.log(Bytes.from(copied).buffer === copied.buffer, Bytes.compare(part, new Uint8Array([2, 8])));
console.log(Bytes.compare(part, Bytes.from([2, 9])), Bytes.compare(part, Bytes.from([2, 9, 0])));
const view = Bytes.from(new ArrayBuffer(8), 2, 3);
view[0] = 7;
console.log(new Uint8Array(view.buffer)[2], view.subarray(1).byteOffset, view.byteLength);
const replacement = view.subarray;
view.subarray = (start, end) => start + end;
console.log(view.slice(1, 4));
view.subarray = replacement;
console.log(JSON.stringify(Bytes.concat([view, part], 4)));
console.log(Bytes.concat([new Uint8Array([3]), part], 6).toString('hex'));
console.log(Bytes.alloc(7, '☃').toString('hex'), Bytes.alloc(4, 257).toString('hex'));

for (const run of [
  () => Bytes.from(1),
  () => Bytes.alloc('3'),
  () => Bytes.alloc(-1),
  () => Bytes.from('x', 'unknown'),
  () => Bytes.from(new ArrayBuffer(2), 3),
  () => Bytes.from(new ArrayBuffer(2), 1, 4),
  () => Bytes.compare([], a),
  () => Bytes.concat([5]),
]) {
  try { run(); }
  catch (error) { console.log(error.name, error.code, error.message); }
}
