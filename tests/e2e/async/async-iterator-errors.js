async function* stream() {}
const prototype = Object.getPrototypeOf(stream.prototype);

async function* delegate(value) {
  yield* value;
}

(async () => {
  for (const method of [prototype.next, prototype.return, prototype.throw]) {
    for (const receiver of [[], /pattern/, new Map(), Promise.resolve()]) {
      const result = method.call(receiver);
      console.log(result instanceof Promise);
      try {
        await result;
      } catch (error) {
        console.log(error.message);
      }
    }
  }

  for (const method of [Symbol("bad"), 1n]) {
    for (const key of [Symbol.iterator, Symbol.asyncIterator]) {
      try {
        await delegate({ [key]: method }).next();
      } catch (error) {
        console.log(error.message);
      }
    }
  }
})();
