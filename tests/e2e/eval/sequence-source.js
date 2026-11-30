function direct() {
  let caller = 3;
  eval((caller++, "var planned = caller * 2"));
  eval(...(caller++, ["planned += caller"]));
  return [caller, planned];
}
console.log(direct());

const originalEval = globalThis.eval;
function changeEval() {
  console.log("argument");
  globalThis.eval = function (value) {
    return this === globalThis ? value : "wrong receiver";
  };
}
console.log(globalThis.eval((changeEval(), "21 * 2")));
console.log(globalThis.eval("21 * 2"));
globalThis.eval = originalEval;

let Build = Function;
function changeConstructor() {
  console.log("constructor argument");
  Build = function (name, source) {
    this.result = name + ":" + source;
  };
}
console.log(new Build((changeConstructor(), "x"), "return x + 1")(30));
console.log(new Build("x", "return x + 1").result);

const Make = Function;
console.log(Make((console.log("primitive"), null)).length);
