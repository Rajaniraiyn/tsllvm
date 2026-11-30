const stringify = require("./index.js");

const data = {
  z: [undefined, NaN, { z: 3, a: true }],
  a: { toJSON() { return { second: 2, first: 1 }; } },
  omit: undefined,
};
console.log(stringify(data));
console.log(stringify({ high: 4, low: 1, middle: 2 }, (a, b) => a.value - b.value));

const cycle = { name: "root" };
cycle.next = cycle;
console.log(stringify(cycle, { cycles: true }));
