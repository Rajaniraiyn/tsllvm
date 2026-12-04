// console.log, console.info, util.inspect and %s format built-in Errors the
// way Node's util.inspect does: the stack, own properties, the cause with
// frames it shares collapsed, AggregateError members, and the constructor
// name when it differs from the stack's name.
const util = require("util");

console.log(new Error("boom"));
class MyError extends Error {}
console.log(new MyError("mine"));
class Plain extends Error {}
console.info(new Plain("plain"));

const coded = new TypeError("bad");
coded.code = "E_BAD";
coded.extra = { a: [1, 2] };
console.log(coded);
console.log({ nested: new RangeError("r") }, [new Error("in array")]);

try {
  null.x;
} catch (error) {
  console.log(error);
}

function inner() {
  throw new Error("inner");
}
try {
  inner();
} catch (error) {
  console.log(new Error("outer", { cause: error }));
}

console.log(new AggregateError([new Error("a"), 1], "many"));

const textOnly = new Error("quiet");
Object.defineProperty(textOnly, "stack", { value: "just text" });
console.log(textOnly);

const renamed = new Error("msg");
renamed.name = "Custom";
console.log(renamed);

console.log("%s|", new Error("percent s"));
console.log(util.inspect(new Error("inspected"), { depth: 0 }));
console.log({ a: { b: { c: { d: Object.assign(new Error("deep"), { k: 1 }) } } } });
console.log({ a: { b: { c: { d: new Error("deep plain") } } } });
