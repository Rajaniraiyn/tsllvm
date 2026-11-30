const species = Object.getOwnPropertyDescriptor(Array, Symbol.species);
console.log(species.get.name, species.get.call(7), species.enumerable, species.configurable);
console.log(Array.prototype.values === Array.prototype[Symbol.iterator]);

const numbers = [2, 4];
let calls = 0;
function Result(length) {
  this.requestedLength = length;
}
Object.defineProperty(Array, Symbol.species, {
  get() {
    calls++;
    return Result;
  },
  configurable: true,
});
const mapped = numbers.map((value) => value * 2);
console.log(calls, mapped instanceof Result, mapped.requestedLength, mapped[0], mapped[1]);
Object.defineProperty(Array, Symbol.species, { value: null, configurable: true });
console.log(Array.isArray(numbers.map((value) => value)));
Object.defineProperty(Array, Symbol.species, species);

const arrayIteratorPrototype = Object.getPrototypeOf(numbers.values());
const stringIteratorPrototype = Object.getPrototypeOf('ab'[Symbol.iterator]());
const next = arrayIteratorPrototype.next;
arrayIteratorPrototype.next = function () {
  const step = next.call(this);
  if (!step.done) step.value++;
  return step;
};
const [first, second] = numbers;
console.log(first, second, stringIteratorPrototype[Symbol.toStringTag]);
arrayIteratorPrototype.next = next;
