const math = Math;
const original = Math.sin;
console.log(math === globalThis.Math, original === math.sin);
console.log(math);
console.log("%o", math);
console.log(Object.getPrototypeOf(math) === Object.prototype);
console.log(Object.prototype.toString.call(math), math[Symbol.toStringTag]);
console.log(Math.E, Math.LN10, Math.LN2, Math.LOG10E, Math.LOG2E, Math.PI, Math.SQRT1_2, Math.SQRT2);
const pi = Object.getOwnPropertyDescriptor(math, "PI");
console.log(pi.value, pi.writable, pi.enumerable, pi.configurable);
const sin = Object.getOwnPropertyDescriptor(math, "sin");
console.log(sin.value.name, sin.value.length, sin.writable, sin.enumerable, sin.configurable);
console.log(Math.max.length, Math.random.length, Math.sumPrecise);

function argument() {
  math.sin = function (x, extra) { return this === math ? x + extra : 0; };
  return 0;
}
console.log(Math.sin(argument(), 4), Math.sin(5, 7), original(1));
let lookups = 0;
Object.defineProperty(math, "sin", {
  configurable: true,
  get() {
    lookups++;
    return function (x) { return this === math ? lookups + x : -1; };
  },
});
console.log(Math.sin(lookups * 10), Math.sin(lookups * 10), lookups);

globalThis.Math = { sin(x) { return this === math ? -1 : x * 2; } };
console.log(Math.sin(9), original(0));
globalThis.Math = math;
delete math.sin;
console.log(typeof Math.sin);
Object.setPrototypeOf(math, { sin(x) { return this === math ? x + 20 : -1; } });
console.log(Math.sin(1));

function shadow(Math) { return Math.sin(10); }
console.log(shadow({ sin(x) { return x + 1; } }));

const a = { valueOf() { console.log("first"); return NaN; } };
const b = { valueOf() { console.log("second"); return Infinity; } };
console.log(Math.max(a, b), Math.hypot(a, b));
function testThrow(fn, value) {
  try {
    fn(value);
  } catch (error) {
    console.log(error.name);
  }
}
testThrow(original, Symbol("x"));
testThrow(x => Math.sqrt(x), Symbol("x"));
testThrow(original, 1n);
testThrow(x => Math.sqrt(x), 1n);
testThrow(x => Math.hypot(Infinity, x), 1n);

const receiver = { valueOf() { return 2; } };
let evaluated = 0;
console.log(Math.abs(receiver, evaluated++), evaluated);
console.log(Math.max(...[1, 4, 3]));
try {
  new Math.abs(4);
} catch (error) {
  console.log(error.name);
}

function watched(x) { return Math.sin(x); }
console.log(watched(2));

const max = Math.max;
Math.max = (left, right) => max(left, right) + 10;
console.log(Math.max(3, 8), max(3, 8));
delete Math.max;
console.log(typeof Math.max);
Math.max = max;
console.log(Math.max(3, 8));
