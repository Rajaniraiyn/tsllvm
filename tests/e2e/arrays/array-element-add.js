// Adding elements to holes and at `length` must still see the prototype
// chain: setters, read-only elements and proxies on Array.prototype or
// Object.prototype, changed prototypes, frozen arrays and read-only lengths.
"use strict";
function fill(label, make) {
  const a = make();
  const log = [];
  try {
    a[0] = "x";
    a[a.length] = "y";
    a.push("z");
    log.push(JSON.stringify(Array.from(a)), a.length);
  } catch (error) {
    log.push(error.constructor.name);
  }
  console.log(label, ...log);
}

fill("plain", () => []);
fill("holes", () => Array(3));
fill("frozen", () => Object.freeze([]));
fill("sealed", () => Object.seal([1]));
fill("readonly length", () => Object.defineProperty([], "length", { writable: false }));
fill("subclass", () => new (class extends Array {})());
fill("own prototype", () => Object.setPrototypeOf([], { __proto__: Array.prototype }));

const sparse = [];
sparse[100000] = 1;
sparse[5] = 2;
console.log("sparse", sparse.length, Object.keys(sparse).join());

// An index key on Object.prototype is found through Array.prototype.
let seen = "";
Object.defineProperty(Object.prototype, "1", {
  configurable: true,
  set(value) { seen += ` object setter ${value}`; },
});
fill("object setter", () => []);
fill("object setter holes", () => Array(4));
console.log("seen", seen);
delete Object.prototype[1];
fill("after delete", () => []);

// An index on Array.prototype is found too.
seen = "";
Object.defineProperty(Array.prototype, "0", {
  configurable: true,
  set(value) { seen += ` array setter ${value}`; },
});
fill("array setter", () => []);
console.log("seen", seen);
delete Array.prototype[0];

Array.prototype[2] = "inherited";
const inherits = [];
inherits[2] = "own";
console.log("inherited element", inherits[2], Array.prototype[2], [].length, [, , ,][2]);
delete Array.prototype[2];

Object.defineProperty(Object.prototype, "3", { configurable: true, value: "ro", writable: false });
try {
  const a = [0, 1, 2];
  a[3] = "w";
  console.log("read-only inherited", a.length, a[3]);
} catch (error) {
  console.log("read-only inherited", error.constructor.name);
}
delete Object.prototype[3];

const proxyProto = new Proxy(Array.prototype, {
  set(target, key, value, receiver) {
    console.log("proxy set", String(key));
    return Reflect.set(target, key, value, receiver);
  },
});
const viaProxy = Object.setPrototypeOf([], proxyProto);
viaProxy[0] = 1;
console.log("proxy", viaProxy.length, Object.keys(viaProxy).join());

Object.setPrototypeOf(Array.prototype, { set 4(value) { console.log("swapped setter", value); } });
const swapped = [0, 1, 2, 3];
swapped[4] = "v";
console.log("swapped", swapped.length);
