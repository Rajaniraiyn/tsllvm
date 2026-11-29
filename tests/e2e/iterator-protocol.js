const iterable = {
  [Symbol.iterator]() {
    console.log("open", this === iterable);
    let index = 0;
    return {
      get next() {
        console.log("get next");
        return function () {
          const value = index++;
          return {
            get done() {
              console.log("done", value);
              return value === 3;
            },
            get value() {
              console.log("value", value);
              return value;
            },
          };
        };
      },
      get return() {
        console.log("get return");
        return function () {
          console.log("close");
          return {};
        };
      },
    };
  },
};

for (const value of iterable) {
  console.log("loop", value);
  if (value === 1) break;
}
const [, value] = iterable;
console.log("bound", value);
const [first, ...remaining] = iterable;
console.log(first, remaining);
console.log([...iterable]);

function sum(first, ...tail) {
  let total = first;
  for (const value of tail) total += value;
  return total;
}
console.log("sum", sum(10, ...iterable, 5));
const receiver = { tag: 6, add(first, ...tail) { return this.tag + first + tail[0]; } };
console.log("method", receiver.add(...[1, 2]));

class Base {
  constructor(a, b) { this.total = a + b; }
}
class Child extends Base {
  constructor(...args) { super(...args); }
}
console.log(new Child(...[4, 5]).total);

function read(...[head, ...tail]) {
  console.log(head, tail.length);
}
read(...[4, 5, 6]);
let a;
const target = {};
[a = 6, target.x, ...target.tail] = [, 7, 8, 9];
console.log(a, target.x, target.tail);

for (const value of [undefined, "A𝄞"]) console.log("array", value);
for (const character of "A𝄞\ud800B") console.log("string", character.length);
const array = [4, , 7];
const keys = array.keys();
console.log(keys.next().value, keys.next().value, keys.next().value, keys.next().done);
console.log(array.values === array[Symbol.iterator], [...array.entries()]);
const string = "A𝄞"[Symbol.iterator]();
console.log(string.next().value, string.next().value, string.next().done);

const growing = [1, 2];
for (const item of growing) {
  console.log("grow", item);
  if (item === 1) growing.push(3);
}
const functions = [];
for (const item of [4, 5]) functions.push(() => item);
console.log("captures", functions[0](), functions[1]());

function iterateArguments(first) {
  first = 9;
  console.log(arguments[Symbol.iterator] === Array.prototype.values);
  return [...arguments];
}
console.log(iterateArguments(1, 2));

const matches = "aba".matchAll(/a/g);
const commonIteratorPrototype = iterator => Object.getPrototypeOf(Object.getPrototypeOf(iterator));
console.log("shared prototype", commonIteratorPrototype(matches) === commonIteratorPrototype([].values()));
console.log([...matches].map(match => match.index));
