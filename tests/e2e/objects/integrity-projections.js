function readAround(object, change) {
  const before = object.x;
  change(object);
  return [before, object.x, object.x];
}

function keepValue(object) {
  Object.defineProperty(object, "x", { value: object.x });
  try {
    Object.setPrototypeOf(object, { x: 99 });
  } catch (error) {
    console.log(error.name);
  }
}

console.log(readAround(Object.freeze({ x: -0 }), object => {
  keepValue(object);
  console.log(Reflect.defineProperty(object, "x", { value: 0 }));
}).map(x => 1 / x));

function fixed(transition) {
  const object = {};
  Object.defineProperty(object, "x", { value: NaN });
  return readAround(transition(object), keepValue);
}
console.log(fixed(Object.seal), fixed(Object.preventExtensions));

console.log(readAround(Object.seal({ x: 3 }), object => {
  Object.defineProperty(object, "x", { value: 4 });
}));

console.log(readAround(Object.preventExtensions({ __proto__: { x: 5 }, x: 6 }), object => {
  delete object.x;
}));

console.log(readAround(Object.preventExtensions({ x: 6 }), object => {
  Object.defineProperty(object, "x", { get() { return 10; } });
}));

const originalFreeze = Object.freeze;
Object.freeze = value => value;
console.log(readAround(Object.freeze({ __proto__: { x: 7 } }), object => {
  Object.setPrototypeOf(object, { x: 8 });
}));
Object.freeze = originalFreeze;

let reads = 0;
console.log(readAround(Object.freeze({ get x() { return ++reads; } }), () => {}));
console.log(readAround(new Proxy(Object.freeze({ x: 9 }), {
  get(target, key) { console.log("trap"); return target[key]; }
}), () => {}));
