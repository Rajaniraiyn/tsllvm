var evalSource = "var local = " + 3 + "; local";
function declare() {
  return [eval(evalSource), local];
}
console.log(declare());

var body = `return ${false} || ${42}`;
console.log(Function(body)());
const { Function: Constructor } = globalThis;
console.log(Constructor.call(null, body)());

let source = 'console.log("not called")';
source = 3;
console.log(eval(source));

const shadowed = 'console.log("outer source")';
function shadow() {
  eval("var shadowed = 4");
  return eval(shadowed);
}
console.log(shadow());

function compound() {
  let outer = 8;
  const inner = (function () {
    outer >>= (eval("var outer = 2"), 1);
    return outer;
  })();
  console.log(inner, outer);
}
compound();
