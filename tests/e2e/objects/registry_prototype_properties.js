console.log(Number.MAX_SAFE_INTEGER, Number.MIN_VALUE, parseInt === Number.parseInt);
const originalParseInt = Number.parseInt;
Number.parseInt = (text, radix) => originalParseInt(text, radix) + 1;
console.log(parseInt("11", 2) === 3, Number.parseInt("11", 2) === 4);

const stringIterator = String.prototype[Symbol.iterator];
String.prototype[Symbol.iterator] = function* () {
  yield stringIterator.call(this).next().value;
  yield "wrapped";
};
console.log([..."ab"]);
String.prototype[Symbol.iterator] = stringIterator;

const mapIterator = Map.prototype[Symbol.iterator];
console.log(mapIterator === Map.prototype.entries, Set.prototype[Symbol.iterator] === Set.prototype.values);
Map.prototype[Symbol.iterator] = function* () {
  yield mapIterator.call(this).next().value[1];
};
console.log([...new Map([["key", 7]])]);
console.log(Uint8Array.prototype[Symbol.iterator] === Uint8Array.prototype.values);

const tags = [new WeakMap(), new WeakSet(), new WeakRef({}), new ArrayBuffer(1), new DataView(new ArrayBuffer(1)), 1n];
console.log("" + tags.map(value => Object.prototype.toString.call(value)).join("|"));
const symbol = Symbol("label");
const description = Object.getOwnPropertyDescriptor(Symbol.prototype, "description");
Object.defineProperty(Symbol.prototype, "description", {
  get() { return description.get.call(this) + "!"; },
});
console.log(symbol.description);
const hasInstance = Object.getOwnPropertyDescriptor(Function.prototype, Symbol.hasInstance);
const datePrimitive = Object.getOwnPropertyDescriptor(Date.prototype, Symbol.toPrimitive);
console.log(hasInstance.writable, hasInstance.configurable, datePrimitive.writable, datePrimitive.configurable);

const BaseError = Error;
const SavedTypeError = TypeError;
console.log(globalThis.Error === BaseError, new URIError("bad").name);
globalThis.TypeError = function (message) { return new SavedTypeError("wrapped " + message); };
console.log(new TypeError("error").message, typeof TypeError);
delete globalThis.TypeError;
console.log(typeof TypeError);
globalThis.TypeError = SavedTypeError;
console.log(new TypeError("error") instanceof BaseError);
