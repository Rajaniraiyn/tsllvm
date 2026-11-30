"use strict";

function update(receiver, value) {
  const old = receiver.x;
  receiver.x = value;
  return old;
}

const first = { x: 1, y: 2 };
const sameShape = { x: 3, y: 4 };
const otherShape = { y: 5, x: 6 };
console.log(update(first, 10), update(first, 11), update(sameShape, 30));
console.log(update(otherShape, 60), update(otherShape, "wide"), otherShape.x);
console.log(update(first, -0), Object.is(first.x, -0));
delete first.x;
console.log(update(first, 12), first.x);

Object.defineProperty(sameShape, "x", {
  get() {
    console.log("get");
    return this.y;
  },
  set(value) {
    console.log("set", value);
  },
});
console.log(update(sameShape, 99));
Object.freeze(otherShape);
try {
  update(otherShape, 42);
} catch (failure) {
  console.log(failure.name, otherShape.x);
}

function invoke(receiver, argument) {
  return receiver.step(argument());
}
const receiver = {
  tag: "receiver",
  step(value) {
    return this.tag + ":" + value;
  },
};
function replace() {
  receiver.step = function (value) {
    return value + ":" + this.tag;
  };
  return 1;
}
console.log(invoke(receiver, replace), invoke(receiver, replace));
