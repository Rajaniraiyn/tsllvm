const { Function: Build, eval: indirect } = globalThis;
const [Constructor] = [Build];
const { constructor: Generator } = function* () {};

console.log(Constructor("x", "return x + 2")(5));
console.log(Generator.call(null, "x", "yield x * 3")(6).next().value);
console.log(Build.call(null, "return 31")());

function lexicalScope() {
  const local = 10;
  return [indirect("typeof local"), eval.call(null, "typeof local"), local];
}
console.log(lexicalScope());
console.log(indirect.apply(null, ["let value = 19; value * 2"]));

const list = ["return 24"];
Object.defineProperty(list, "0", {
  get() {
    console.log("get argument");
    Build.apply = function (self, actual) {
      return () => this === Build && actual === list && self === null;
    };
    return "return 24";
  }
});
console.log(Build.apply(null, list)());
console.log(Build.apply(null, list)());
delete Build.apply;

const evalList = ["23"];
let reads = 0;
Object.defineProperty(evalList, "0", {
  get() {
    reads++;
    return 29;
  },
});
console.log(indirect.apply(null, evalList), reads);

function directAlias() {
  const eval = indirect;
  const local = 21;
  return eval("local + 1");
}
console.log(directAlias());
