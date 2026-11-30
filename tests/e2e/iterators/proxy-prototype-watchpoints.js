function first(source) {
  for (const value of source) return value;
}

const array = [3, 4];
const set = new Set([5, 6]);
const map = new Map([["a", 7], ["b", 8]]);
const parent = Object.getPrototypeOf(Object.getPrototypeOf(array.values()));
let reads = 0;
let closes = 0;

console.log(first(array), first(set), first(map)[1]);
Object.setPrototypeOf(parent, new Proxy(Object.prototype, {
  has() { throw new Error("IteratorClose must use get"); },
  get(target, key, receiver) {
    if (key !== "return") return Reflect.get(target, key, receiver);
    reads++;
    return function () {
      closes++;
      return { done: true };
    };
  },
}));
const [head] = array;
console.log(head, first(set), first(map)[1], reads, closes);
