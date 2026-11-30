const key = {};
const middle = Symbol("middle");
const value = { text: "value" };
const first = new WeakMap([[key, middle]]);
const second = new WeakMap([[middle, value]]);
const keys = new WeakSet([middle]);
const ref = new WeakRef(key);

console.log(ref.deref() === key, keys.has(first.get(key)), second.get(middle).text);
queueMicrotask(() => {
  const target = ref.deref();
  console.log(target === key, second.get(first.get(target)) === value);
});
