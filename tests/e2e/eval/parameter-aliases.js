const text = "(class { static value = 34 })";
const buildClass = function (evaluate) {
  const local = "caller";
  return [evaluate(text), evaluate("typeof local")];
};
function forward(evaluate) {
  return buildClass(evaluate);
}
const first = forward(eval);
const second = forward(eval);
console.log(first[0].value, first[1], first[0] === second[0]);
console.log(forward((source) => source.length));

function direct(eval) {
  let caller = 17;
  return [eval("var fromEval = caller + 3"), typeof fromEval, caller];
}
console.log(direct(eval));
console.log(direct((source) => source.length));

function build(make) {
  return make("x", "yield x + 4");
}
const Generator = Object.getPrototypeOf(function* () {}).constructor;
console.log(build(Generator)(38).next().value);
console.log(build((name, body) => name + ":" + body));
