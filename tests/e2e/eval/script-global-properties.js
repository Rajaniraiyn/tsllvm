var visible = 4;
let lexical = 8;
function read() { return visible; }
console.log(globalThis.visible, globalThis.read === read);
console.log(Object.getOwnPropertyDescriptor(globalThis, "visible").configurable);

console.log((0, eval)("var visible = 6; visible"), visible, read());
console.log(eval("var visible; visible"), eval("visible += 1"), globalThis.visible);
console.log(Function("return visible")(), Function("visible = 9; return visible")(), visible);
console.log((0, eval)("var introduced = 3; introduced"), globalThis.introduced);
console.log(delete globalThis.visible, delete globalThis.introduced);
console.log(typeof introduced);

try {
  (0, eval)("var lexical = 1");
} catch (error) {
  console.log(error.name, error.message);
}
console.log(lexical);
// difftest: script
