'use strict';

const realm = globalThis;
const convert = BigInt;
const wide = 18446744073709551617n;
const boxed = Object(wide);
console.log(realm.BigInt === convert, realm.JSON === JSON);
console.log(Object.getPrototypeOf(boxed) === convert.prototype, boxed instanceof convert);
console.log(Object.prototype.toString.call(boxed), boxed.valueOf() === wide, boxed.toString(16));
console.log(boxed, typeof wide, typeof Symbol('tag'), Object.is(wide, 18446744073709551617n));
console.log(Number(boxed), Number(-wide), String(boxed), Boolean(0n), Boolean(boxed));
console.log(Number(9007199254740993n), Number(9007199254740995n));
console.log(Number((1n << 100n) + (1n << 47n)), Number((1n << 100n) + (1n << 47n) + 1n));
console.log(Number((1n << 1024n) - (1n << 970n)), Number((1n << 1024n) - (1n << 970n) - 1n));

const hints = { [Symbol.toPrimitive](hint) { console.log(hint); return '42'; } };
console.log(BigInt(hints));
const update = { value: { [Symbol.toPrimitive](hint) { console.log(hint); return 8n; } } };
console.log(update.value++, update.value);
try { console.log(JSON.stringify(boxed)); } catch (e) { console.log(e.name, e.message); }
convert.prototype.toJSON = function (key) { return key + ':' + this.toString(); };
console.log(JSON.stringify({ boxed, primitive: wide }));
delete convert.prototype.toJSON;

const descriptor = Object.getOwnPropertyDescriptor(realm, 'BigInt');
console.log(descriptor.writable, descriptor.enumerable, descriptor.configurable);
function replace() {
  realm.BigInt = function (value) { return this === undefined ? value + 100n : 0n; };
  return 2n;
}
console.log(BigInt(replace()), BigInt(3n), convert(3n));
delete realm.BigInt;
console.log(typeof BigInt);
try { BigInt(1); } catch (e) { console.log(e.name); }
realm.BigInt = convert;
console.log(BigInt(4), (4n).constructor === convert);
