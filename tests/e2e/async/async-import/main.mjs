process.nextTick(() => console.log("tick"));
queueMicrotask(() => console.log("job"));
const first = import("./counter.mjs");
const second = import("./counter.mjs");
first.then(namespace => {
  console.log("first", namespace.count);
  namespace.increment();
});
second.then(namespace => {
  console.log("second", namespace.count);
  import("./counter.mjs").then(again => console.log("same", again === namespace));
});
console.log("entry");
