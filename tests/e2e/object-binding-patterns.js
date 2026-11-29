"use strict";

let seen = "";
const proto = { inherited: 7, set data(v) { seen += "setter" + v; } };
const source = {
  __proto__: proto,
  get omit() { seen += "omit"; return undefined; },
  get data() { seen += "data"; delete this.later; return 8; },
  later: 9,
  ["__proto__"]: 10,
};

function omitKey() { return "omit"; }
const { [omitKey()]: first = 1, missing: second = first + 1, inherited, ...rest } = source;
console.log(first, second, inherited, rest.data, rest.later, rest.__proto__, seen);

const spread = { __proto__: proto, ...null, ...undefined, ...source, ..."ab" };
console.log(spread.data, spread.inherited, spread.__proto__, spread[0], spread[1], seen);

let assigned;
const output = {};
function assignmentKey() { seen += "key"; return "result"; }
const returned = ({ data: output[assignmentKey()], missing: assigned = 5 } = source);
console.log(output.result, assigned, returned === source, seen);

try {
  throw { nested: { value: 42 } };
} catch ({ nested: { value } }) {
  console.log("caught", value);
}

try {
  const { [assignmentKey()]: bad } = null;
  console.log(bad);
} catch (e) {
  console.log(e.name, e.message, seen);
}

for (const { length } in { foo: 1, x: 2 }) {
  console.log("length", length);
}

try {
  const input = undefined;
  const { missing } = input;
  console.log(missing);
} catch (e) {
  console.log(e.message);
}

try {
  const { x = 1 } = null;
  console.log(x);
} catch (e) {
  console.log(e.message);
}
