async function main() {
  const order = [];
  const mapperThis = { multiplier: 3 };
  const source = {
    get length() { order.push("length"); return 2; },
    get 0() { order.push("first"); return Promise.resolve(2); },
    get 1() { order.push("second"); return 5; },
  };
  function Result(...args) {
    order.push(`construct:${args.join(",")}`);
  }
  const pending = Array.fromAsync.call(Result, source, function (value, index) {
    order.push(`map:${value}:${index}`);
    return Promise.resolve(value * this.multiplier);
  }, mapperThis);
  order.push("returned");
  const result = await pending;
  console.log(result instanceof Result, result.length, result[0], result[1]);
  console.log(order.join(","));

  console.log((await Array.fromAsync([Promise.resolve(7), 8])).join(","));
  const value = Promise.resolve(10);
  let next = 0;
  const asyncItems = {
    [Symbol.asyncIterator]() { return this; },
    [Symbol.iterator]() { throw "sync iterator selected"; },
    next() { return Promise.resolve(next++ ? { done: true } : { value }); },
    return() {
      order.push("closed");
      return Promise.resolve({ done: true });
    },
  };
  console.log((await Array.fromAsync(asyncItems))[0] === value);
  next = 0;
  try {
    await Array.fromAsync(asyncItems, () => Promise.reject("mapper error"));
  } catch (error) {
    console.log(error === "mapper error", order[order.length - 1]);
  }

  const invalid = Array.fromAsync(null);
  console.log(invalid instanceof Promise, Array.fromAsync.length);
  try { await invalid; } catch (error) { console.log(error.name, error.message); }
}

main();
