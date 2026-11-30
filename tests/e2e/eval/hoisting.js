globalThis.hoisted = "outer";
function make(run) {
  const read = () => [typeof hoisted, hoisted];
  console.log(read());
  if (run) {
    console.log(eval("typeof hoisted; var hoisted = 8; hoisted"));
    console.log(eval("hoisted += 2; hoisted"));
  }
  return read;
}
console.log(make(false)());
console.log(make(true)());
console.log(globalThis.hoisted);

function remove() {
  console.log(typeof local);
  eval("var local = 4");
  console.log(local, delete local, typeof local);
  eval("function local() { return 5; }");
  console.log(local(), eval("delete local"), typeof local);
}
remove();

function preserve() {
  eval("var fresh = 6");
  eval("var fresh");
  return fresh;
}
console.log(preserve());
delete globalThis.hoisted;

function lexicalOuter() {
  let shared = "lexical";
  return function inner(run) {
    const read = () => shared;
    if (run) eval("var shared = 21;");
    const readFromEval = eval("() => shared");
    console.log(read(), readFromEval());
    console.log(eval("delete shared"), readFromEval());
  };
}
const inner = lexicalOuter();
inner(false);
inner(true);

function nestedOuter(run) {
  if (run) eval("var depth = 1");
  return function nestedInner(run) {
    if (run) eval("var depth = 2");
    const read = eval("() => typeof depth + ':' + depth");
    console.log(read(), eval("delete depth"), typeof depth);
  };
}
nestedOuter(true)(true);

let reassigned = 1;
function createDuringAssignment() {
  reassigned = eval("var reassigned; 2");
  console.log(reassigned);
}
createDuringAssignment();
console.log(reassigned);
