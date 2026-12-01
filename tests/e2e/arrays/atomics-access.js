const words = new Int16Array(new SharedArrayBuffer(8), 2);
console.log(Atomics.store(words, 0, 65535.75), words[0]);
console.log(Atomics.add(words, 0, 4), Atomics.sub(words, 0, 1));
console.log(Atomics.or(words, 0, 8), Atomics.and(words, 0, 6));
console.log(Atomics.xor(words, 0, 3), Atomics.exchange(words, 0, 5));
console.log(Atomics.compareExchange(words, 0, 3, 8), Atomics.compareExchange(words, 0, 5, 8));
console.log(Atomics.load(words, 0), Atomics.isLockFree(4), Atomics.isLockFree(3));
console.log(Atomics.pause());

const big = new BigUint64Array(1);
const load = Atomics.load;
console.log(Atomics.store(big, 0, -1n), load(big, 0), Atomics.add(big, 0, 1n), load(big, 0));

const buffer = new ArrayBuffer(8, { maxByteLength: 8 });
const tracking = new Int32Array(buffer);
const order = [];
try {
  Atomics.compareExchange(tracking, {
    valueOf() { order.push("index"); return 1; },
  }, {
    valueOf() { order.push("expected"); buffer.resize(4); return 0; },
  }, {
    valueOf() { order.push("replacement"); return 4; },
  });
} catch (error) {
  console.log(error.name, order.join(" "));
}

Atomics.load = () => "replacement";
console.log(Atomics.load(words, 0), load(words, 0));

const key = "Atomics";
const namespace = globalThis[key];
console.log(Reflect.ownKeys(namespace).map((name) => String(name)).join(" "));
console.log(Object.getPrototypeOf(namespace) === Object.prototype,
  Object.prototype.toString.call(namespace), Object.keys(namespace).length);
const method = Object.getOwnPropertyDescriptor(namespace, "compareExchange");
console.log(method.value.name, method.value.length, method.writable,
  method.enumerable, method.configurable);
const tag = Object.getOwnPropertyDescriptor(namespace, Symbol.toStringTag);
console.log(tag.value, tag.writable, tag.enumerable, tag.configurable);
console.log([1, 2, 4, 8, 1.5, 4.25, NaN].map((width) => Atomics.isLockFree(width)).join(" "));
try {
  Atomics.pause({ valueOf() { throw "unexpected conversion"; } });
} catch (error) {
  console.log(error.name, error.message);
}
console.log(Atomics.pause(-10), Atomics.pause(0));
for (const invalid of [
  new Float16Array(1),
  new DataView(new ArrayBuffer(1)),
  [],
  Object.create(null),
]) {
  try {
    load(invalid, 0);
  } catch (error) {
    console.log(error.name, error.message);
  }
}
const detachable = new ArrayBuffer(4);
try {
  Atomics.store(new Int32Array(detachable), {
    valueOf() { detachable.transfer(); return 0; },
  }, {
    valueOf() { console.log("store value coercion"); return 4; },
  });
} catch (error) {
  console.log(error.name, error.message);
}
