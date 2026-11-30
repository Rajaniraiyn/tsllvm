const prototype = Object.prototype;
const defineGetter = prototype.__defineGetter__;
const defineSetter = prototype.__defineSetter__;
const lookupGetter = prototype.__lookupGetter__;
const lookupSetter = prototype.__lookupSetter__;
for (const fn of [defineGetter, defineSetter, lookupGetter, lookupSetter]) {
  const desc = Object.getOwnPropertyDescriptor(prototype, fn.name);
  console.log(fn.name, fn.length, desc.writable, desc.enumerable, desc.configurable);
}

const name = Symbol("name");
const key = { [Symbol.toPrimitive](hint) { console.log("key", hint); return name; } };
const parent = {};
const child = Object.create(parent);
const get = function () { console.log("read", this === child); return 11; };
const set = function (value) { console.log("write", this === child, value); };
console.log(defineGetter.call(parent, key, get));
console.log(defineSetter.call(parent, name, set));
console.log(lookupGetter.call(child, name) === get, lookupSetter.call(child, name) === set);
console.log(child[name]);
child[name] = 20;
Object.defineProperty(child, name, { value: 0 });
console.log(child.__lookupGetter__(name), child.__lookupSetter__(name));

const proxy = new Proxy({}, {
  getOwnPropertyDescriptor(target, key) { console.log("own trap", key === name); },
  getPrototypeOf() { console.log("prototype trap"); return parent; },
});
console.log(lookupGetter.call(proxy, name) === get);
try { defineGetter.call(parent, key, 5); } catch (error) { console.log(error.name, error.message); }
try { lookupSetter.call(null, key); } catch (error) { console.log(error.name, error.message); }

prototype.__lookupGetter__ = function (key) { return lookupGetter.call(this, key); };
console.log(parent.__lookupGetter__(name) === get);
