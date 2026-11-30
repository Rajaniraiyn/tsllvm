async function* sequence() {
  try {
    console.log("entered");
    yield Promise.resolve(1);
    yield await Promise.resolve(2);
  } finally {
    yield 3;
    console.log("closed");
  }
}
const iterator = sequence();
console.log(iterator[Symbol.asyncIterator]() === iterator);
const a = iterator.next();
const b = iterator.return(4);
const c = iterator.next();
const d = iterator.next();
console.log(a === b);
a.then(item => console.log("a", item.value, item.done));
b.then(item => console.log("b", item.value, item.done));
c.then(item => console.log("c", item.value, item.done));
d.then(item => console.log("d", item.value, item.done));

async function loops() {
  for await (const value of [Promise.resolve(10), 11]) console.log("array", value);
  for await (const value of sequence()) {
    console.log("loop", value);
    if (value === 2) break;
  }
  const custom = {
    [Symbol.asyncIterator]() { return this; },
    get next() {
      console.log("get next");
      return function () {
        return Promise.resolve({ value: this === custom ? 8 : 0, done: false });
      };
    },
    return() { console.log("return called"); return Promise.reject("cleanup"); },
  };
  try {
    for await (const value of custom) {
      console.log("custom", value);
      throw "body";
    }
  } catch (error) {
    console.log("throw preserved " + error);
  }
  try {
    for await (const value of custom) {
      console.log("break", value);
      break;
    }
  } catch (error) {
    console.log("close rejected " + error);
  }
}
loops();

async function* outer() {
  yield* [Promise.resolve(21), 22];
  return 23;
}
(async () => {
  const values = outer();
  const item = await values.next();
  const returned = await values.return(Promise.resolve(24));
  console.log("delegated", item.value, item.done, returned.value, returned.done, values.next.length, values.return.length, values.throw.length);
})();

(async () => {
  const bad = {};
  try {
    for await (const item of bad) console.log(item);
  } catch (error) {
    console.log(error.message);
  }
  try {
    for await (const item of null) console.log(item);
  } catch (error) {
    console.log(error.message);
  }
  const invalid = {
    [Symbol.asyncIterator]() { return this; },
    next() { return Promise.resolve(7); },
  };
  try {
    for await (const item of invalid) console.log(item);
  } catch (error) {
    console.log("invalid result", error.name, error.message);
  }
})();
