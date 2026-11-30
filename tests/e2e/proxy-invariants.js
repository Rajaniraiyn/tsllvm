const fixed = Object.defineProperty({}, "x", { value: 1 });
const fixedWritable = Object.defineProperty({}, "x", { value: 1, writable: true });
const accessor = Object.defineProperty({}, "x", { get: undefined });
const sealed = Object.preventExtensions({ x: 1 });
const symbol = Symbol("key");
function check(name, result, action, target = {}) {
  const proxy = new Proxy(target, { [name]: () => result });
  try { console.log(name, action(proxy)); }
  catch (err) { console.log(err.name, err.message); }
}

check("getPrototypeOf", 1, Reflect.getPrototypeOf);
check("getPrototypeOf", null, Reflect.getPrototypeOf, sealed);
check("setPrototypeOf", true, p => Reflect.setPrototypeOf(p, null), sealed);
check("setPrototypeOf", false, p => Object.setPrototypeOf(p, null));
check("isExtensible", false, Reflect.isExtensible);
check("isExtensible", true, Reflect.isExtensible, sealed);
check("preventExtensions", true, Reflect.preventExtensions);
check("preventExtensions", false, Object.preventExtensions);
check("getOwnPropertyDescriptor", 1, p => Object.getOwnPropertyDescriptor(p, "x"));
check("getOwnPropertyDescriptor", undefined, p => Reflect.getOwnPropertyDescriptor(p, "x"), fixed);
check("getOwnPropertyDescriptor", undefined, p => Reflect.getOwnPropertyDescriptor(p, "x"), sealed);
check("getOwnPropertyDescriptor", {}, p => Reflect.getOwnPropertyDescriptor(p, "z"), sealed);
check("getOwnPropertyDescriptor", {}, p => Reflect.getOwnPropertyDescriptor(p, "x"));
check("getOwnPropertyDescriptor", { value: 2 }, p => Reflect.getOwnPropertyDescriptor(p, "x"), fixed);
check("getOwnPropertyDescriptor", { value: 1 }, p => Reflect.getOwnPropertyDescriptor(p, "x"), fixedWritable);
check("defineProperty", false, p => Object.defineProperty(p, "x", {}));
check("defineProperty", true, p => Reflect.defineProperty(p, "z", {}), sealed);
check("defineProperty", true, p => Reflect.defineProperty(p, "x", { configurable: false }));
check("defineProperty", true, p => Reflect.defineProperty(p, "x", { configurable: false }), { x: 1 });
check("defineProperty", true, p => Reflect.defineProperty(p, "x", { value: 2 }), fixed);
check("defineProperty", true, p => Reflect.defineProperty(p, "x", { writable: false }), fixedWritable);
check("has", false, p => "x" in p, fixed);
check("has", false, p => "x" in p, sealed);
check("get", 2, p => p.x, fixed);
check("get", 2, p => p.x, accessor);
check("get", 0, p => p.x, Object.defineProperty({}, "x", { value: -0 }));
check("get", NaN, p => Number.isNaN(p.x), Object.defineProperty({}, "x", { value: NaN }));
check("set", true, p => Reflect.set(p, "x", 2), fixed);
check("set", true, p => Reflect.set(p, "x", 2), accessor);
check("set", false, p => Reflect.set(p, "x", 2));
check("set", false, p => { "use strict"; p.x = 2; });
check("deleteProperty", true, p => Reflect.deleteProperty(p, "x"), fixed);
check("deleteProperty", true, p => Reflect.deleteProperty(p, "x"), sealed);
check("deleteProperty", false, p => { "use strict"; delete p.x; });
check("ownKeys", 1, Reflect.ownKeys);
check("ownKeys", [1], Reflect.ownKeys);
check("ownKeys", [symbol, symbol], Reflect.ownKeys);
check("ownKeys", [], Reflect.ownKeys, fixed);
check("ownKeys", [], Reflect.ownKeys, sealed);
check("ownKeys", ["x", "extra"], Reflect.ownKeys, sealed);
check("construct", 1, p => new p(), function () {});

const revocable = Proxy.revocable({}, {});
revocable.revoke();
for (const name of ["getPrototypeOf", "setPrototypeOf", "isExtensible", "preventExtensions",
  "getOwnPropertyDescriptor", "defineProperty", "has", "get", "set", "deleteProperty", "ownKeys"]) {
  try {
    Reflect[name](revocable.proxy, name === "setPrototypeOf" ? null : "x", {});
  } catch (err) {
    console.log(err.name, err.message);
  }
}

check("setPrototypeOf", false, p => { p.__proto__ = null; });
for (const run of [
  () => Object.setPrototypeOf(new Proxy(sealed, {}), null),
  () => new Proxy({}, { get: 1 }).x,
]) {
  try { run(); } catch (err) { console.log(err.name, err.message); }
}
