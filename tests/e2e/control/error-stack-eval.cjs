function outer() {
  "use strict";
  return eval("function leaf() { /* 😺 */ return new Error('nested'); }\nleaf()");
}

Error.stackTraceLimit = 3;
console.log(outer().stack);

Error.prepareStackTrace = (error, frames) =>
  frames.map((site) => [
    site.toString(),
    site.isEval(),
    site.getEvalOrigin(),
    site.getFileName(),
    site.getScriptNameOrSourceURL(),
    site.getLineNumber(),
    site.getColumnNumber(),
    site.getPosition(),
    site.getEnclosingLineNumber(),
    site.getEnclosingColumnNumber(),
    site.getThis() === globalThis,
  ]);

for (const frame of outer().stack) console.log(JSON.stringify(frame));
const named = eval("new Error('named')\n//# sourceURL=stack-eval.js").stack[0];
console.log(JSON.stringify(named));
const nested = eval("eval(\"new Error('nested eval')\")").stack[0];
console.log(JSON.stringify(nested));
const indirect = eval;
for (const frame of indirect("new Error('indirect')").stack) {
  console.log(JSON.stringify(frame));
}
const trimmed = indirect("const target = {}; Error.captureStackTrace(target, eval); target");
console.log(JSON.stringify(trimmed.stack[0]));
