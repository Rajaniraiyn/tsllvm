"use strict";

const symbol = Symbol("key");
const parent = {
  get accessor() { return this; },
  set assigned(value) { this.saved = value; },
};
const target = Object.create(parent);
const receiver = { saved: 0 };
Object.defineProperty(target, "fixed", { value: 1 });
target.b = 2;
target[3] = 3;
target[1] = 1;
target[symbol] = 4;

console.log(Reflect.get(target, "accessor", receiver) === receiver);
console.log(Reflect.get(target, "accessor", undefined) === undefined);
console.log(Reflect.get(target, "accessor") === target);
console.log(Reflect.set(target, "assigned", 7, receiver), receiver.saved);
console.log(Reflect.set(target, "b", 8, receiver), target.b, receiver.b);
console.log(Reflect.set(target, "b", 8, undefined), Reflect.set(target, "fixed", 8));
console.log(Reflect.has(target, "accessor"), Reflect.has(target, "absent"));
console.log(Reflect.getOwnPropertyDescriptor(target, "accessor"));
console.log(Reflect.getOwnPropertyDescriptor(target, "fixed"));
console.log(Reflect.ownKeys(target), Reflect.get(target, symbol));
console.log(Reflect.deleteProperty(target, "fixed"), Reflect.deleteProperty(target, "b"));
console.log(Reflect.defineProperty(target, "fixed", { value: 2 }));
console.log(Reflect.defineProperty(target, "visible", { value: 9, enumerable: true }));
console.log(Reflect.getPrototypeOf(target) === parent, Reflect.setPrototypeOf(parent, target));
console.log(Reflect.setPrototypeOf(target, null), Reflect.getPrototypeOf(target));
console.log(Reflect.isExtensible(target), Reflect.preventExtensions(target));
console.log(Reflect.isExtensible(target), Reflect.setPrototypeOf(target, null));
console.log(Reflect.setPrototypeOf(target, parent), Reflect.set(target, "new", 1));
console.log(Reflect.defineProperty(target, "new", { value: 1 }));
console.log(Reflect.ownKeys(Object("ab")));

const array = [0, 1, 2];
Object.defineProperty(array, "1", { configurable: false });
console.log(Reflect.set(array, "length", 0), array.length, Reflect.ownKeys(array));
const typed = new Uint8Array(2);
console.log(Reflect.set(typed, "0", 257), Reflect.get(typed, "0"));
console.log(Reflect.deleteProperty(typed, "0"), Reflect.defineProperty(typed, "-1", { value: 1 }));
console.log(Reflect.ownKeys(typed));
const view = new Uint8Array(new ArrayBuffer(2, { maxByteLength: 4 }));
console.log(Reflect.preventExtensions(view), Reflect.isExtensible(view));

const log = [];
const key = { toString() { log.push("key"); return "x"; } };
const descriptor = { get value() { log.push("descriptor"); return 4; } };
try { Reflect.defineProperty(1, key, descriptor); } catch (error) { console.log(error.message); }
console.log(Reflect.defineProperty(receiver, key, descriptor), log);
try { Reflect.setPrototypeOf(receiver, 1); } catch (error) { console.log(error.message); }

const savedGet = Reflect.get;
function replaceGet() {
  Reflect.set(Reflect, "get", () => "replacement");
  return receiver;
}
console.log(Reflect.get(replaceGet(), "x"), Reflect.get(receiver, "x"), savedGet(receiver, "x"));
console.log(Reflect[Symbol.toStringTag], Reflect.defineProperty.length);
