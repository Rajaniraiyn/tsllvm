// difftest: disallow-string-codegen
function code() {
  return { toString() { console.log("coerced"); return "return 1"; } };
}
const Generator = (function* () {}).constructor;
const Async = (async function () {}).constructor;
const AsyncGenerator = (async function* () {}).constructor;
for (const Compile of [Function, Generator, Async, AsyncGenerator]) {
  try {
    new Compile(code(), code());
  } catch (error) {
    console.log(error instanceof EvalError, error.name, error.message);
  }
}
