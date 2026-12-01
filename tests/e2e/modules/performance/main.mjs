import hooks, { performance as named } from "node:perf_hooks";
import { syncBuiltinESMExports } from "node:module";
import required from "./require.cjs";

const original = performance;
const first = original.now();
const start = original.timeOrigin;
const second = named.now();
console.log(hooks === required, named === original);
console.log(typeof first, Number.isFinite(first), first >= 0, second >= first);
console.log(Number.isFinite(start), start === named.timeOrigin, start > 0);
console.log(Math.abs(start + second - Date.now()) < 1000);
console.log(original instanceof Performance, Object.prototype.toString.call(original));

const proto = Object.getPrototypeOf(original);
const descriptor = Object.getOwnPropertyDescriptor(proto, "timeOrigin");
const globalDescriptor = Object.getOwnPropertyDescriptor(globalThis, "performance");
console.log(descriptor.get.name, descriptor.enumerable);
console.log(globalDescriptor.get.name, globalDescriptor.set.name, globalDescriptor.enumerable);
for (const call of [
  () => original.now.call({}),
  () => descriptor.get.call({}),
  () => Object.create(original).now(),
  () => new Performance(),
]) {
  try {
    call();
  } catch (error) {
    console.log(error.name, error.code, error.message);
  }
}

globalThis.performance = 0;
console.log(performance, required.performance === original);
const now = original.now;
original.now = () => 42;
console.log(named.now(), now.call(original) >= second);
hooks.performance = { now: () => 7 };
console.log(named === original, required.performance.now());
syncBuiltinESMExports();
console.log(named === hooks.performance, named.now());
