import console from "node:console";

function evaluate(value) {
  return [Math.abs(value), Math.pow(value, 2), Math.max(value, 2)];
}

const value = { valueOf() { return -3; } };
const original = Math.pow;
console.log(...evaluate(value));
Math.pow = (base, exponent) => original(base, exponent) + 1;
console.log(...evaluate(value));
