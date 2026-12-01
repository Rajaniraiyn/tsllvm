function collect(a, b, c) {
  return String(a) + "|" + String(b) + "|" + String(c);
}

const args = [4, , 6];
Object.setPrototypeOf(args, {
  get 1() {
    args[2] = 8;
    return 5;
  },
});
console.log(Reflect.apply(collect, null, args));
console.log(collect.apply(null, new Uint8Array([1, 2])));

function Pair(a, b) {
  this.result = a + b;
}
console.log(Reflect.construct(Pair, { 0: "a", 1: "b", length: 2 }).result);

const invalidKeys = {
  get 0() {
    console.log("first key");
    return 12;
  },
  get 1() {
    console.log("late key");
    return "late";
  },
  length: 2,
};
try {
  Reflect.ownKeys(new Proxy({}, { ownKeys() { return invalidKeys; } }));
} catch (error) {
  console.log(error.name);
}
