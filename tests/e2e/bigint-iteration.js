'use strict';

function* argumentsForConversion() {
  yield '18446744073709551617';
}

function* patchDuringArguments() {
  BigInt.asUintN = () => 99n;
  yield 64;
  yield -1n;
}

function* accumulate() {
  let total = 0n;
  for (const value of [1n, 18446744073709551616n].values()) {
    total += value;
    yield total++;
  }
  yield total;
}

const convert = BigInt;
const wrap = BigInt.asUintN;
console.log(convert(...argumentsForConversion()));
console.log(BigInt.asUintN(...patchDuringArguments()));
console.log(BigInt.asUintN(64, -1n), wrap(64, -1n));
console.log(...accumulate());
const [first, ...rest] = accumulate();
console.log(first, ...rest);

function* delegate(value) {
  yield* value;
}

try { delegate(2n).next(); } catch (e) { console.log(e.name, e.message); }
BigInt.prototype[Symbol.iterator] = function* () {
  yield this;
  yield this + 1n;
};
console.log(...delegate(18446744073709551617n));
delete BigInt.prototype[Symbol.iterator];
