const Build = Function;
const source = ["value", "return value + 3"];
console.log(new Build(...source)(4));
console.log((0, Function)(...["return 12"])());

const Generator = (function* () {}).constructor;
const iterator = new Generator(...["value", "yield value * 2"])(6);
console.log(iterator.next().value);

const indirect = eval;
console.log(indirect(...["let inside = 20; inside + 2"]));
function direct() {
  eval(...["var local = 3"]);
  return local;
}
console.log(direct());

let Compile = Function;
const body = ["return 43"];
body[Symbol.iterator] = function* () {
  console.log("spread");
  Compile = function (text) { return () => text; };
  yield "return 43";
};
console.log(Compile(...body)());
console.log(Compile(...body)());

const evalArgs = ["5 * 2", "ignored"];
evalArgs[Symbol.iterator] = function* () {
  yield "5 * 2";
  yield { toString() { throw new Error("must not coerce"); } };
};
console.log(indirect(...evalArgs));
