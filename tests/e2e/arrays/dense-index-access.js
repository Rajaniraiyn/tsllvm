"use strict";

function read(values, index) {
  return values[index];
}

function store(values, index, value) {
  return values[index] = value;
}

const values = [1, , 3];
Object.setPrototypeOf(values, {
  get 1() { return "inherited"; },
  set 1(value) { console.log("setter", value); },
});

console.log(read(values, -0), store(values, -0, 1.25), read(values, 0));
console.log(read(values, 1), store(values, 1, "hole"));
console.log(store(values, 1.5, "fraction"), read(values, 1.5));
console.log(read(values, { toString() { console.log("key"); return "0"; } }));
console.log(store(values, 2, -0), 1 / read(values, 2));
console.log(values[0] = values[0] + 1, values[0]);
console.log(values[0] = "packed widening", values[0]);
console.log((values[-1] = "negative"), values[-1], values[1]);
console.log(values[1] = "inherited setter");
console.log(new Uint8Array([7, 8])[1]);

Object.defineProperty(values, "2", { writable: false });
try {
  store(values, 2, 4);
} catch (error) {
  console.log(error.name, 1 / read(values, 2));
}

function checkedIndex(initialized) {
  const array = [10];
  switch (initialized) {
    case true:
      let index = 0;
    case false:
      return array[index] = array[index] + 1;
  }
}

console.log(checkedIndex(true));
try {
  checkedIndex(false);
} catch (error) {
  console.log(error.name);
}
