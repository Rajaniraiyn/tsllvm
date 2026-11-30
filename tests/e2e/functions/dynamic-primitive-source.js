const Build = Function;
const small = 1e-7;
const wide = 0x123456789abcdefn;
console.log(Function(null).toString());
console.log(new Build(-0).toString());
console.log(Build(...[small]).toString());
console.log(Build.apply(null, [-wide]).toString());
console.log(Build.call(null, true).toString());

const AsyncFunction = (async function () {}).constructor;
const GeneratorFunction = (function* () {}).constructor;
console.log(AsyncFunction(1e21).toString());
console.log(new GeneratorFunction(false).toString());

let chosen = small;
function make() {
  return Build(chosen);
}
console.log(make().toString());
chosen = 1e-7;
console.log(make().toString());

let Alias = Function;
function callAlias() {
  return Alias(true);
}
console.log(callAlias().toString());
Alias = (value) => typeof value;
console.log(callAlias());

console.log(eval(17), (0, eval)(...[true]), eval.apply(null, [null]));
