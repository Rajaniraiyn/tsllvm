"use strict";

function update(receiver, value) {
  const old = receiver[-0];
  receiver[0] = value;
  return old;
}

const dense = [10, 20];
console.log(update(dense, -0), Object.is(dense[0], -0));
console.log(Object.is(update(dense, "wide"), -0), dense[0], dense.length);
Object.defineProperty(dense, "length", { writable: false });
console.log(update(dense, 30), dense[0], dense.length);

const inherited = [, 2];
Object.setPrototypeOf(inherited, {
  get 0() {
    console.log("inherited get", this.length);
    return 7;
  },
  set 0(value) {
    console.log("inherited set", value);
  },
});
console.log(update(inherited, 9), Object.hasOwn(inherited, 0));

Object.freeze(dense);
try {
  update(dense, 40);
} catch (failure) {
  console.log(failure.name, dense[0]);
}

console.log(update(new Uint8Array([5]), 260));
console.log(update({ 0: "ordinary" }, 7));

const named = [1, 2];
named[1.5] = "fraction";
named[4294967295] = "named";
console.log(named[1.5], named[4294967295], named[1], named.length);
