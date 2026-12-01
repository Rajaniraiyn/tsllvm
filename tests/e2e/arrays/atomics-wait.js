const buffer = new SharedArrayBuffer(16, { maxByteLength: 32 });
const words = new Int32Array(buffer);
const alias = new BigInt64Array(buffer, 8);
console.log(Atomics.wait(words, 0, 1));
console.log(Atomics.wait(words, 0, 0, -1));
console.log(Atomics.wait(alias, 0, 0n, 2));
console.log(Atomics.waitAsync(words, 1, 1, NaN).value);
const expired = Atomics.waitAsync(words, 1, 0, 0);
console.log(Object.keys(expired).join(" "), expired.async, expired.value);

const order = [];
try {
  Atomics.waitAsync(words, {
    valueOf() { order.push("index"); buffer.grow(32); return 6; },
  }, {
    valueOf() { order.push("expected"); return 1; },
  }, {
    valueOf() { order.push("timeout"); throw "timeout conversion"; },
  });
} catch (error) {
  console.log(order.join(" "), String(error));
}
try {
  Atomics.wait(new Int32Array(1), {
    valueOf() { throw "unexpected conversion"; },
  }, 0, 0);
} catch (error) {
  console.log(error.name, error.message);
}
console.log(Atomics.notify(new Int32Array(1), 0, {
  valueOf() { console.log("notify count coercion"); return 1; },
}));

const atomics = Atomics;
const wait = atomics["waitAsync"];
const one = wait(alias, 0, 0n, Infinity);
const two = wait(words, 2, 0, 100);
const later = wait(words, 1, 0);
console.log(one.async, one.value instanceof Promise);
one.value.then((value) => {
  console.log("first", value);
  console.log("notify from reaction", Atomics.notify(words, 1));
  setImmediate(() => console.log("immediate"));
});
two.value.then((value) => console.log("second", value));
const keepAlive = setTimeout(() => {}, 1000);
later.value.then((value) => {
  console.log("later", value);
  wait(words, 3, 0, 5).value.then((value) => {
    console.log("other", value, Atomics.notify(words, 3));
    clearTimeout(keepAlive);
    wait(words, 0, 0, 1000).value.then(() => console.log("late timeout"));
  });
});
console.log("notify", Atomics.notify(words, 2, 0), Atomics.notify(words, 2, 1.9));
console.log("notify", Atomics.notify(alias, 0), Atomics.notify(words, 2));
queueMicrotask(() => console.log("microtask"));
