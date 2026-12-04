const { Linter } = require("eslint");
const linter = new Linter({ configType: "flat" });
const rules = { eqeqeq: "error", "no-debugger": "error", "no-unreachable": "error", "no-var": "warn", "no-unused-vars": "error", "prefer-const": "error" };
const messages = linter.verify("var x = 1; if (x == 2) { debugger } function f() { return; g(); }\nlet y = 3; console.log(y)", [{ rules }]);
for (const m of messages) console.log(`${m.line}:${m.column} ${m.ruleId} ${m.message}`);
const fixed = linter.verifyAndFix("var a = 1; let b = a; console.log(b)", [{ rules: { "no-var": "error", "prefer-const": "error" } }]);
console.log(fixed.fixed, fixed.output);
