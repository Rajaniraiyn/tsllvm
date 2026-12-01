"use strict";

function strictArguments() {
  return arguments;
}

const args = strictArguments();
const callee = Object.getOwnPropertyDescriptor(args, "callee");
const thrower = callee.get;
console.log(callee.set === thrower, callee.configurable, callee.enumerable);
console.log(Object.getOwnPropertyDescriptor(strictArguments(), "callee").get === thrower);
console.log(Object.isFrozen(thrower), thrower.name === "", thrower.length);
console.log(Object.getPrototypeOf(thrower) === Function.prototype);
console.log(Object.getOwnPropertyNames(thrower).join(","));

try {
  console.log(args.callee);
} catch (error) {
  console.log(error instanceof TypeError);
}
try {
  args.callee = null;
} catch (error) {
  console.log(error instanceof TypeError);
}
