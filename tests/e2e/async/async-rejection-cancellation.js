const first = Promise.reject("first");
const early = Promise.reject("early");
const second = Promise.reject("second");
const tail = Promise.reject("tail");
let next;

queueMicrotask(() => {
  tail.catch(reason => console.log("caught", reason));
  early.catch(reason => console.log("caught", reason));
});

process.on("unhandledRejection", (reason, promise) => {
  console.log("reported", reason, promise === first || promise === second || promise === next);
  if (promise === first) {
    // This batch is already being reported. A new rejection is still pending.
    second.catch(value => console.log("caught", value));
    Promise.reject("new early").catch(value => console.log("caught", value));
    next = Promise.reject("next batch");
    first.catch(value => console.log("caught", value));
  }
});

process.on("rejectionHandled", promise => {
  console.log("handled", promise === first);
});
