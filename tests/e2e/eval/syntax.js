const indirect = globalThis.eval;
const cases = [
  () => indirect("break"),
  () => indirect("continue"),
  () => indirect("label: break other"),
  () => indirect("throw\n1"),
  () => indirect("function ("),
  () => indirect("export {};"),
  () => indirect("import.meta"),
  () => indirect("import x from 'unused';"),
  () => indirect('"use strict"; delete x;'),
  () => indirect('"use strict"; 01;'),
  () => indirect('"use strict"; "\\01";'),
  () => indirect('"use strict"; var arguments;'),
  () => indirect('"use strict"; function f(a,a){}'),
  () => indirect("class A { read() { return this.#unknown; } }"),
  () => indirect("await 1"),
  () => indirect("let a = 1; a a"),
  () => indirect("yield 1"),
  () => indirect("/x/qq"),
  () => indirect("1n2"),
];

for (const evaluate of cases) {
  try {
    evaluate();
  } catch (error) {
    console.log(error instanceof SyntaxError, error.message);
  }
}

function strict() {
  "use strict";
  console.log(eval("#!/usr/bin/env node\n42"));
  try {
    eval("var eval;");
  } catch (error) {
    console.log(error instanceof SyntaxError, error.message);
  }
}
strict();
