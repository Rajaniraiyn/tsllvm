// difftest: script
const Compile = globalThis["Function"];
var count = 10;
try {
  Compile("return lexical")();
} catch (error) {
  console.log(error instanceof ReferenceError, error.message);
}
try {
  Compile("lexical = 0")();
} catch (error) {
  console.log(error instanceof ReferenceError, error.message);
}
let lexical = 20;
function replaceable() { return 1; }
const update = Compile("count += 1; lexical += 1; replaceable = () => 2");
update();
console.log(count, lexical, replaceable(), Compile("return lexical")());
