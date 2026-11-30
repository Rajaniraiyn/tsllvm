async function producer() { return 7; }

(async () => {
  console.log("start");
  console.log("finish", await producer());
})();
queueMicrotask(() => console.log("peer"));

const original = Object.getOwnPropertyDescriptor(Promise.prototype, "constructor");
Object.defineProperty(Promise.prototype, "constructor", {
  get() {
    console.log("read constructor", this instanceof Promise);
    return original.value;
  },
});
(async () => console.log("materialized", await producer()))();
Object.defineProperty(Promise.prototype, "constructor", original);
