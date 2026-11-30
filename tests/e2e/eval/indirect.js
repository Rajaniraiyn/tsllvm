const alias = globalThis.eval;
const program = "let inside = 5; " + "inside * 2";
function run() {
  const inside = 90;
  console.log(alias(program), inside);
  console.log((0, eval)("typeof inside"), globalThis["eval"]("this === globalThis"));
}
run();

console.log(alias(/* no source */), alias(17), alias(null));
const value = { toString() { throw new Error("must not coerce"); } };
console.log(alias(value) === value);

console.log(alias('"use strict"; var hidden = 7; (() => hidden)')());
console.log(typeof hidden, typeof globalThis.hidden);
console.log(alias('"directive"; var __tsllvmEvalVar;'));
console.log(Object.hasOwn(globalThis, "__tsllvmEvalVar"), typeof __tsllvmEvalVar);
globalThis.eval("var __tsllvmEvalVar = 4; function __tsllvmEvalFunction() { return __tsllvmEvalVar + 1; }");
console.log(__tsllvmEvalFunction(), globalThis.__tsllvmEvalVar);
console.log(Object.getOwnPropertyDescriptor(globalThis, "__tsllvmEvalVar").configurable);
console.log(delete globalThis.__tsllvmEvalVar, typeof __tsllvmEvalVar);
delete globalThis.__tsllvmEvalFunction;

console.log((0, eval)(`1; if (false) { 8; }`));
console.log(alias("1; {}; var __tsllvmEvalEmpty;"));
console.log(alias("for (let i = 0; i < 3; i++) { i * 2; }"));
console.log(alias("1; try { throw 0; } catch { 2; } finally { 3; }"));
console.log(alias("switch (2) { case 1: 5; break; case 2: 6; break; }"));

try {
  alias("return 1");
} catch (error) {
  console.log(error.name, error.message);
}
try {
  globalThis.eval("let x; let x;");
} catch (error) {
  console.log(error.name, error.message);
}
Object.defineProperty(globalThis, "__tsllvmEvalRestricted", {value: 1, configurable: true, writable: false});
console.log(alias("function __tsllvmEvalRestricted() { return 2; } __tsllvmEvalRestricted()"));
delete globalThis.__tsllvmEvalRestricted;

function replace() {
  globalThis.eval = function (source) { return this === globalThis && source; };
}
console.log(globalThis.eval("20 + 2", replace()));
console.log(globalThis.eval("20 + 2"));
console.log(alias("20 + 2"));
globalThis.eval = alias;
