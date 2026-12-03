const order = [];
const key = {
  [Symbol.toPrimitive](hint) {
    order.push(hint);
    return "key";
  },
};
const pair = {
  get 0() {
    order.push("get key");
    return key;
  },
  get 1() {
    order.push("get value");
    return 3;
  },
};
const symbol = Symbol("entry");
const fromEntries = Object.fromEntries;
const result = fromEntries.call(null, [pair, ["key", 4], ["__proto__", 5], [symbol, 6]]);
console.log(order.join(","), result.key, result[symbol]);
console.log(Object.getPrototypeOf(result) === Object.prototype, Object.hasOwn(result, "__proto__"), result.__proto__);

function* failingEntries() {
  try {
    yield [{
      [Symbol.toPrimitive]() {
        throw "bad key";
      },
    }, 1];
  } finally {
    order.push("closed");
  }
}

try {
  Object.fromEntries(failingEntries());
} catch (error) {
  console.log(error === "bad key", order[3]);
}

Object.fromEntries = () => ({ replaced: true });
console.log(Object.fromEntries([]).replaced, fromEntries([["original", 7]]).original);
