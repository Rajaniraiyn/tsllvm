Object.defineProperty(Object.prototype, "getAtomicsForTest", {
  configurable: true,
  get() {
    "use strict";
    return this.Atomics;
  },
});
const atomics = globalThis.getAtomicsForTest;
delete Object.prototype.getAtomicsForTest;

const words = new Int32Array(new SharedArrayBuffer(4));
const pending = atomics.waitAsync(words, 0, 0);
pending.value.then((value) => console.log(value));
console.log(atomics.notify(words, 0));
