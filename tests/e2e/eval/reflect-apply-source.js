const evaluate = eval;
const Build = Function;
const originalApply = Reflect.apply;

function measure() {
  const local = 50;
  return [Reflect.apply(evaluate, null, ["typeof local"]), local];
}
console.log(measure());
console.log(Reflect.apply(Build, null, ["x", "return x + 1"])(41));

let gets = 0;
const list = ["21 * 2"];
Object.defineProperty(list, "0", {
  get() {
    return ++gets === 1 ? "21 * 2" : 73;
  },
});
console.log(Reflect.apply(evaluate, null, list), gets);
console.log(Reflect.apply(evaluate, null, list), gets);

function replaceApply() {
  Reflect.apply = function (target, receiver, args) {
    return this === Reflect && target === evaluate && args[0];
  };
  return ["22 * 2"];
}

const args = ["22 * 2"];
console.log(Reflect.apply(evaluate, null, (replaceApply(), args)));
console.log(Reflect.apply(evaluate, null, args));
Reflect.apply = originalApply;
console.log(Reflect.apply(evaluate, null, args));

let missing = ["var shouldNotExist = 1"];
missing = null;
try {
  Reflect.apply(evaluate, null, missing);
} catch (error) {
  console.log(error.name, error.message);
}
console.log(evaluate.apply(null, missing), typeof shouldNotExist);
