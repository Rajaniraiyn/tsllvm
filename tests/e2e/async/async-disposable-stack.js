"use strict";

async function run() {
  class Derived extends AsyncDisposableStack {}
  const original = new Derived();
  const proto = AsyncDisposableStack.prototype;
  console.log(AsyncDisposableStack.length, proto.disposeAsync === proto[Symbol.asyncDispose]);
  console.log(Object.prototype.toString.call(original), Object.getOwnPropertyNames(proto).join(","));

  original.defer(() => { throw "last"; });
  original.adopt(5, function (value) {
    console.log("adopt", this, value, arguments.length);
    return Promise.reject(undefined);
  });
  const fallback = {
    [Symbol.dispose]() {
      console.log("sync fallback", this === fallback);
      return { get then() { console.log("ignored"); } };
    },
  };
  console.log(original.use(fallback) === fallback);
  original.use({ [Symbol.asyncDispose]() { console.log("async disposal"); throw "first"; } });
  const stack = original.move();
  console.log(original.disposed, stack.disposed, stack instanceof Derived);
  const promise = stack.disposeAsync();
  console.log("after start", stack.disposed, promise instanceof Promise);
  queueMicrotask(() => console.log("queued"));
  try { await promise; }
  catch (error) { console.log(error instanceof SuppressedError, error.error, error.suppressed.error, error.suppressed.suppressed); }
  console.log("again", await stack.disposeAsync());

  const empty = new AsyncDisposableStack();
  empty.use(null);
  empty.disposeAsync().then(() => console.log("null registration settled"));
  queueMicrotask(() => console.log("after null registration"));
  try { await proto.disposeAsync.call({}); }
  catch (error) { console.log(error.name, error.message); }
}
run();
