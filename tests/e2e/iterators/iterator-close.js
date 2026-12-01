function source(next, close) {
  return {
    [Symbol.iterator]() {
      return { next, return: close };
    },
  };
}
function next() {
  return { done: false, value: 1 };
}
function badClose() {
  console.log("closing");
  throw 9;
}
try {
  for (const value of source(next, badClose)) throw value;
} catch (error) {
  console.log("incoming throw", error === 1);
}
try {
  for (const value of source(next, badClose)) break;
} catch (error) {
  console.log("break replaced", error === 9);
}
const bad = source(() => 1, () => { console.log("unexpected close"); });
try {
  for (const value of bad) console.log(value);
} catch (error) {
  console.log(error.name, error.message);
}
const badValue = source(() => ({ get value() { throw 8; } }), badClose);
try {
  const [value] = badValue;
  console.log("unexpected value");
} catch (error) {
  console.log("value getter threw");
}
function rest(input) { const [...values] = input; return values; }
function aggregate(input) { return new AggregateError(input).errors; }
for (const collect of [rest, input => [...input], input => Uint8Array.from(input), aggregate, input => new Set(input)]) {
  try { collect(badValue); }
  catch (error) { console.log("collection value getter threw", error === 8); }
}
const empty = source(() => ({ done: true, get value() { throw 8; } }), badClose);
for (const value of empty) console.log("unexpected value");
console.log("empty aggregate", aggregate(empty).length);
let steps = 0;
const finite = source(() => {
  if (steps++ === 0) return { value: undefined };
  return { done: true, get value() { throw 8; } };
}, badClose);
const errors = aggregate(finite);
console.log("aggregate exhaustion", steps, errors.length, Object.hasOwn(errors, 0));
steps = 0;
console.log("set value", new Set().union(new Set(finite)).has(undefined));
steps = 0;
Promise.all(finite).then(values => console.log("promise value", values.length, values[0] === undefined));
Promise.all(badValue).catch(error => console.log("promise step threw", error === 8));
function early() {
  for (const item of source(next, () => { console.log("close on return"); return {}; })) {
    try {
      return item;
    } finally {
      console.log("body finally");
    }
  }
}
console.log(early());
outer: for (const value of [1, 2]) {
  for (const _ of source(next, () => { console.log("close inner"); return {}; })) {
    console.log(value);
    continue outer;
  }
}

const prototype = Object.getPrototypeOf([].values());
const originalNext = prototype.next;
let leaked;
prototype.return = function () {
  leaked = this;
  return {};
};
for (const value of [7, 8]) {
  console.log("first", value);
  prototype.next = function () { return { done: true }; };
  break;
}
console.log(leaked.next().done, originalNext.call(leaked).value);
delete prototype.return;
console.log([...[1, 2]].length);
prototype.next = originalNext;
const originalIterator = Array.prototype[Symbol.iterator];
Array.prototype[Symbol.iterator] = function () {
  return { next() { return { done: true }; } };
};
console.log([...[1, 2]].length);
Array.prototype[Symbol.iterator] = originalIterator;
