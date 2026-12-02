const order = [];
const thenable = {
  get then() {
    order.push("get then");
    return function (resolve, reject) {
      order.push("call then", this === thenable, resolve.name, reject.name);
      resolve(7);
      reject("ignored");
    };
  },
};
const resolved = Promise.resolve(thenable);
order.push("resolve returned", Promise.resolve(resolved) === resolved);
resolved.then(value => order.push("fulfilled", value));

const failed = Promise.resolve({
  get then() {
    order.push("get throwing then");
    throw "getter";
  },
});
failed.catch(error => order.push("caught", error));
Promise.reject("direct").catch(error => order.push("rejected", error));

class Child extends Promise {
  constructor(executor) {
    order.push("child constructor");
    super(executor);
  }
}
const child = Promise.reject.call(Child, "child");
order.push(child instanceof Child);
child.catch(error => order.push("rejected", error));

queueMicrotask(() => order.push("marker"));
setImmediate(() => console.log(JSON.stringify(order)));
