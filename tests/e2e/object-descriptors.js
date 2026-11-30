function attempt(action) {
  try {
    action();
    console.log("ok");
  } catch (error) {
    console.log(error.name);
  }
}

const ordinary = { value: 1 };
function load(object) { return object.value; }

console.log(load(ordinary));
let reads = 0;
function getter() { return ++reads; }
Object.defineProperty(ordinary, "value", { get: getter });
console.log(load(ordinary), load(ordinary));
Object.defineProperty(ordinary, "value", { writable: true });
console.log(load(ordinary));
ordinary.value = 4;
Object.seal(ordinary);
ordinary.value = 5;
console.log(load(ordinary), Object.isSealed(ordinary), Object.isFrozen(ordinary));
Object.freeze(ordinary);
ordinary.value = 6;
attempt(() => { "use strict"; ordinary.value = 7; });
console.log(load(ordinary), Object.isFrozen(ordinary), delete ordinary.value);
attempt(() => Object.defineProperty(ordinary, "value", { value: 5 }));
attempt(() => Object.defineProperty(ordinary, "value", { value: 6 }));
attempt(() => Object.defineProperty(ordinary, "value", { configurable: true }));
attempt(() => Object.defineProperty(ordinary, "value", { enumerable: false }));
attempt(() => Object.defineProperty(ordinary, "value", { get: getter }));

let setterValue = 0;
const accessors = {
  get item() { return setterValue; },
  set item(value) { setterValue = value; },
};
const beforeFreeze = Object.getOwnPropertyDescriptor(accessors, "item");
Object.freeze(accessors);
accessors.item = 8;
const afterFreeze = Object.getOwnPropertyDescriptor(accessors, "item");
console.log(accessors.item, afterFreeze.get === beforeFreeze.get,
            afterFreeze.set === beforeFreeze.set, afterFreeze.configurable);
attempt(() => Object.defineProperty(accessors, "item", { get: beforeFreeze.get }));
attempt(() => Object.defineProperty(accessors, "item", { get: undefined }));

const fixed = Object.create(null, { nan: { value: NaN }, zero: { value: -0 } });
attempt(() => Object.defineProperty(fixed, "nan", { value: NaN }));
attempt(() => Object.defineProperty(fixed, "zero", { value: -0 }));
attempt(() => Object.defineProperty(fixed, "zero", { value: +0 }));
const inheritsFixed = Object.create(fixed);
inheritsFixed.zero = 4;
console.log(Object.hasOwn(inheritsFixed, "zero"), Object.is(inheritsFixed.zero, -0));

const target = {};
const symbol = Symbol("entry");
const bag = {
  get first() {
    console.log("first", Object.hasOwn(target, "first"));
    return { value: 11 };
  },
  get second() {
    console.log("second", Object.hasOwn(target, "first"));
    return { value: 12 };
  },
  [symbol]: { value: 13 },
};
console.log(Object.defineProperties(target, bag) === target);
const descriptors = Object.getOwnPropertyDescriptors(target);
console.log(Object.keys(descriptors).join(","), descriptors.first.value,
            descriptors.second.enumerable, descriptors[symbol].value);
console.log(Object.getOwnPropertyDescriptors("ab")[1].value,
            Object.getOwnPropertyDescriptors("ab").length.writable);
const noPartial = {};
attempt(() => Object.defineProperties(noPartial, {
  first: { value: 1 },
  later: { get: getter, value: 2 },
}));
console.log(Object.hasOwn(noPartial, "first"));
const partial = Object.create(null, { fixed: { value: 0 } });
attempt(() => Object.defineProperties(partial, {
  first: { value: 1 },
  fixed: { value: 2 },
  last: { value: 3 },
}));
console.log(partial.first, partial.fixed, Object.hasOwn(partial, "last"));
Object.preventExtensions(target);
console.log(Object.isExtensible(target));
attempt(() => Object.defineProperties(target, { first: {}, missing: { value: 0 } }));

const elements = [10, 20, 30];
Object.defineProperty(elements, "1", { configurable: false });
attempt(() => Object.defineProperty(elements, "length", { value: 0, writable: false }));
console.log(elements.length, Object.hasOwn(elements, "2"),
            Object.getOwnPropertyDescriptors(elements).length.writable);
Object.defineProperty(elements, "0", { get: getter });
console.log(elements[0]);
Object.freeze(elements);
elements[1] = 99;
console.log(elements[1], Object.isFrozen(elements), Object.isSealed(elements));
attempt(() => Object.defineProperty(elements, "length", { value: 4 }));

const reentered = [1, 2, 3];
let conversions = 0;
const length = { valueOf() { conversions++; Object.freeze(reentered); return 1; } };
reentered.length = length;
console.log(conversions, reentered.length, Object.isFrozen(reentered));

const view = new Uint8Array(2);
Object.defineProperties(view, { 0: { value: 17 }, named: { value: 18, writable: true, configurable: true } });
attempt(() => Object.defineProperty(view, "0", { configurable: false }));
attempt(() => Object.defineProperty(view, "-0", { value: 3 }));
attempt(() => Object.seal(view));
const viewDescriptors = Object.getOwnPropertyDescriptors(view);
console.log(view[0], viewDescriptors[0].configurable, viewDescriptors.named.configurable,
            Object.isExtensible(view), Object.isSealed(view), Object.isFrozen(view));
attempt(() => Object.freeze(view));
console.log(Object.getOwnPropertyDescriptor(view, "named").writable, Object.isFrozen(view));
console.log(Object.isFrozen(Object.freeze(new Uint8Array(0))));

class ReturnsClosed {
  constructor() { return Object.preventExtensions({}); }
}
class AddsField extends ReturnsClosed {
  field = 1;
}
attempt(() => new AddsField());
