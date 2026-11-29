const prior = console.log;
const saved = Object.defineProperty;
const proto = { get answer() { return this.base + 2; } };
const obj = Object.create(proto, { base: { value: 40, writable: true, enumerable: true } });
prior(obj.answer, Object.getPrototypeOf(obj) === proto, proto.isPrototypeOf(obj));
prior(obj.hasOwnProperty("base"), Object.hasOwn(obj, "answer"), obj.propertyIsEnumerable("base"));
const descriptor = Object.getOwnPropertyDescriptor(obj, "base");
prior(descriptor.value, descriptor.writable, descriptor.enumerable, descriptor.configurable);
const copy = Object.assign({}, obj, "xy", null);
prior(copy.base, copy[0], copy[1], copy.answer);
Object.seal(obj);
obj.base = 9;
prior(obj.answer, Object.isSealed(obj), Object.isFrozen(obj));
Object.freeze(obj);
obj.base = 2;
prior(obj.base, Object.isFrozen(obj), Object.isExtensible(obj), delete obj.base);
const fixed = Object.preventExtensions({});
fixed.no = 1;
prior(Object.hasOwn(fixed, "no"), Object.isSealed(fixed));
prior(Object.is(-0, 0), Object.is(NaN, NaN), Object.is(copy, obj));
Object.setPrototypeOf(copy, null);
prior(Object.getPrototypeOf(copy), copy.toString);
const globallyDefined = Object.getOwnPropertyDescriptor(globalThis, "globalThis");
prior(globallyDefined.value === globalThis, globallyDefined.writable,
      globallyDefined.enumerable, globallyDefined.configurable);
saved(console, "log", { value: text => prior("defined", text) });
console.log("watchpoint");

function mapped(parameter) {
  Object.defineProperty(arguments, "0", { value: 2 });
  const beforeFreeze = Object.getOwnPropertyDescriptor(arguments, "0");
  prior(parameter, beforeFreeze.value, beforeFreeze.writable);
  Object.freeze(arguments);
  parameter = 3;
  prior(parameter, arguments[0], Object.isFrozen(arguments));
}
mapped(1);
