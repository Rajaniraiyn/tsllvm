const words = new Int32Array(new SharedArrayBuffer(4));
const result = Atomics.waitAsync(words, 0, 0, Infinity);
result.value.then((value) => console.log("resolved", value));
console.log("notified", Atomics.notify(words, 0));
