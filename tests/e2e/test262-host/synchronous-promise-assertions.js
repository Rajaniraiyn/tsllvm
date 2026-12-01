// difftest: test262-host

let closed = false;
const input = {
  [Symbol.iterator]() {
    return {
      next() { throw "iteration failed"; },
      return() { closed = true; return {}; },
    };
  },
};
Promise.all(input);
console.log(closed);
queueMicrotask(() => console.log("checkpoint completed"));
