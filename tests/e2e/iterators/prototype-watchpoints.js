let closes = 0;
let getters = 0;
function first(source) {
  for (const value of source) return value;
}
function destructure(source) {
  const [head] = source;
  return head;
}

const array = [3, 4];
const map = new Map([["a", 5], ["b", 6]]);
const set = new Set([7, 8]);
const arrayIterator = Array.prototype[Symbol.iterator];
const iteratorPrototype = Object.getPrototypeOf(arrayIterator.call(array));
const iteratorParent = Object.getPrototypeOf(iteratorPrototype);
console.log(first(array), first(map)[1], first(set), destructure(array));
Object.defineProperty(Object.prototype, "return", {
  configurable: true,
  get() {
    getters++;
    return function () {
      closes++;
      return { done: true };
    };
  },
});
console.log(first(array), first(map)[1], first(set), destructure(array));
console.log(getters, closes, [...array], [...set]);
delete Object.prototype.return;
console.log(first(array), first(set), getters, closes);

Object.setPrototypeOf(iteratorPrototype, {
  return() {
    closes += 10;
    return { done: true };
  },
});
console.log(destructure(array), closes);
Object.setPrototypeOf(iteratorPrototype, iteratorParent);
Array.prototype[Symbol.iterator] = function* () { yield 12; yield 14; };
console.log(first(array), destructure(array), [...array]);
Array.prototype[Symbol.iterator] = arrayIterator;
console.log(first(array), closes);

let assigned;
Object.defineProperty(Object.prototype, "0", {
  configurable: true,
  set(value) { assigned = value; },
});
const target = Array(1);
target[0] = 17;
const copied = [...array];
const head = destructure(copied);
delete Object.prototype[0];
console.log(assigned, Object.hasOwn(target, "0"), copied[0], head);
