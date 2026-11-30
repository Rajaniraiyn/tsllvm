const prefix = "return ";
const body = prefix + "a + arguments[1]";
const f = Function("a", body);
console.log(f(20, 22), f.name, f.length);
console.log(JSON.stringify(f.toString()));
console.log(new Function("a = 2", "return { value: a }")().value);
console.log(Function("a // comment", `return a`)(9));
console.log(Function("a", "a", "return a")(1, 2));
console.log(Function("return typeof anonymous")());

globalThis.dynamicFunctionGlobal = 17;
function fromLocal() {
  const dynamicFunctionGlobal = 20;
  return Function('"use strict"; return dynamicFunctionGlobal')();
}
console.log(fromLocal(), Function("return this === globalThis")());
console.log(Function('"use strict"; return this')());
const readNewTarget = Function("return new.target");
console.log(readNewTarget(), new readNewTarget() === readNewTarget);

try {
  Function("a", "return )");
} catch (error) {
  console.log(error instanceof SyntaxError, error.message);
}
try {
  Function("a){}); (function(b", "");
} catch (error) {
  console.log(error instanceof SyntaxError, error.message);
}
try {
  Function("a", "a", '"use strict";');
} catch (error) {
  console.log(error instanceof SyntaxError, error.message);
}
try {
  Function("a = 0", '"use strict";');
} catch (error) {
  console.log(error instanceof SyntaxError, error.message);
}

try {
  Function("a b", "");
} catch (error) {
  console.log(error instanceof SyntaxError, error.message);
}
try {
  Function("...a, b", "");
} catch (error) {
  console.log(error instanceof SyntaxError, error.message);
}
try {
  Function('"use strict"; with ({}) {}');
} catch (error) {
  console.log(error instanceof SyntaxError, error.message);
}

const original = Function;
const replacement = () => "replacement";
const captured = Function(void (globalThis.Function = replacement), "return 9");
console.log(captured(), Function("return 10"));
globalThis.Function = original;
console.log(Function("return 11")());

function rejectedString() {
  return {
    toString() {
      throw new TypeError("source coercion");
    },
  };
}
try {
  Function(rejectedString());
} catch (error) {
  console.log(error.name, error.message);
}

const fromPrototype = Object.getPrototypeOf(() => {}).constructor;
const empty = Object.seal(new fromPrototype());
console.log(fromPrototype === Function, empty(), empty.name, empty.length, Object.isSealed(empty));
console.log(JSON.stringify(empty.toString()), new empty() instanceof empty);
console.log(Function() !== Function());
