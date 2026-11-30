// RUN: %tsllvm build %e2e/tooling/driver.js --emit=tokens --print=size -o - 2>&1 | FileCheck %s --check-prefix=TOKENS
// RUN: %tsllvm build %e2e/tooling/driver.js --emit=ast -o - | FileCheck %s --check-prefix=AST
// TOKENS: "kind":
// TOKENS: "start":
// TOKENS: "end":
// TOKENS: "text": "console"
// TOKENS: tsllvm-size: {{[1-9][0-9]*}} bytes -
// AST: "type": "Program"
// AST: "type": "CallExpression"
