// difftest: compare-stderr
const iterable = {
  [Symbol.iterator]() {
    return {
      next() {
        return { value: 1, done: false };
      },
      return() {
        console.log("closed");
        throw "close";
      },
    };
  },
};

Array.from(iterable, () => {
  throw 7;
});
