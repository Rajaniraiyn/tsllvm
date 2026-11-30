async function* iterate() {
  try {
    yield 1;
  } finally {
    console.log("generator cleanup");
  }
}

const iterator = iterate();
const dispose = iterator[Symbol.asyncDispose];
const prototype = Object.getPrototypeOf(Object.getPrototypeOf(Object.getPrototypeOf(iterator)));
const descriptor = Object.getOwnPropertyDescriptor(prototype, Symbol.asyncDispose);
console.log(dispose.name, dispose.length, descriptor.writable, descriptor.enumerable, descriptor.configurable);

iterator.next().then(() => iterator[Symbol.asyncDispose]()).then(value => {
  console.log("generator disposed", value);
});

const receiver = {
  get return() {
    console.log("lookup");
    return function (...args) {
      console.log("call", this === receiver, args.length);
      return {
        get then() {
          console.log("then lookup");
          return resolve => {
            console.log("then call");
            resolve("ignored");
          };
        },
      };
    };
  },
};
dispose.call(receiver).then(value => console.log("custom disposed", value));
dispose.call({ return: null }).then(value => console.log("missing return", value));
dispose.call({ get return() { throw "lookup failed"; } }).catch(console.log);
dispose.call({ return() { throw "call failed"; } }).catch(console.log);
dispose.call({ return() { return Promise.reject("rejected return"); } }).catch(console.log);
dispose.call({ return: 1 }).catch(error => console.log(error.message));
queueMicrotask(() => console.log("microtask"));
