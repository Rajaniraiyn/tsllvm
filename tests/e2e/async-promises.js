const saved = Promise;
const executor = new Promise((resolve, reject) => {
  console.log("executor");
  resolve(7);
  reject("ignored");
});
console.log(executor instanceof Promise, Promise.resolve(executor) === executor);
executor.finally(() => {
  console.log("finally");
  return Promise.resolve("ignored");
}).then(value => console.log("finally result", value));
Promise.reject("kept").finally(() => {}).catch(reason => console.log("original", reason));
Promise.resolve(0).finally(() => { throw "replacement"; }).catch(reason => console.log(reason));

const cell = Promise.withResolvers();
Promise.all([1, cell.promise, 3]).then(items => console.log("all", items[0], items[1], items[2]));
Promise.race([cell.promise, 4]).then(value => console.log("race", value));
Promise.allSettled([Promise.reject("no"), 7]).then(items =>
  console.log("settled", items[0].status, items[0].reason, items[1].status, items[1].value));
Promise.any([Promise.reject("no"), 8]).then(value => console.log("any", value));
Promise.any([Promise.reject("a"), Promise.reject("b")]).catch(error =>
  console.log(error instanceof AggregateError, error instanceof Error, error.name,
              error.message, error.errors[0], error.errors[1]));
queueMicrotask(() => cell.resolve(2));

class Child extends Promise {}
const child = Child.resolve(6);
console.log(child instanceof Child, child.then(value => value) instanceof Child);
class Other extends Promise {
  static get [Symbol.species]() { return saved; }
}
const fromOther = Other.resolve(1).then(value => value);
console.log(fromOther instanceof Promise, fromOther instanceof Other);
const originalThen = saved.prototype.then;
saved.prototype.then = function (fulfilled, rejected) {
  console.log("replacement then");
  return originalThen.call(this, fulfilled, rejected);
};
saved.resolve(11).then(value => console.log("wrapped", value));
(async () => console.log("intrinsic await", await saved.resolve(12)))();
saved.prototype.then = originalThen;

const throwing = saved.resolve(0);
Object.defineProperty(throwing, "constructor", { get() { throw "constructor"; } });
(async () => {
  try { await throwing; } catch (reason) { console.log("" + reason); }
})();
console.log("after await constructor");

globalThis.Promise = function replacement(value) { return "custom " + value; };
console.log(Promise(2));
(async () => console.log("intrinsic Promise", await executor))();
globalThis.Promise = saved;

try {
  saved.all.call(null, []);
} catch (error) {
  console.log(error.message);
}
try {
  saved.prototype.then.call([]);
} catch (error) {
  console.log(error.message);
}
try {
  new saved([]);
} catch (error) {
  console.log(error.message);
}
