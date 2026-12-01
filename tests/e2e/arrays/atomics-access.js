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
