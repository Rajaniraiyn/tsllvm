const ordinary = {
  get first() {
    delete this.second;
    return "value";
  },
  second: "removed",
};
Object.defineProperty(ordinary, "hidden", { value: true });
console.log(Object.keys(ordinary).join("|"));
console.log(Object.values(ordinary).join("|"), Object.keys(ordinary).join("|"));
console.log(Object.keys("ab").join("|"));

const symbol = Symbol("skipped");
const trace = [];
const proxy = new Proxy({ a: 1, b: 2, [symbol]: 3 }, {
  ownKeys() {
    trace.push("keys");
    return ["b", symbol, "a"];
  },
  getOwnPropertyDescriptor(target, key) {
    trace.push(String(key));
    if (key === "b") delete target.a;
    return Reflect.getOwnPropertyDescriptor(target, key);
  },
});
console.log(Object.keys(proxy).join("|"), trace.join("|"));
