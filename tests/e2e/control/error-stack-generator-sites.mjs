Error.stackTraceLimit = 3;
function* work() {
  try {
    yield new Error("next");
  } catch {
    yield new Error("throw");
  } finally {
    yield new Error("return");
  }
}
const first = work();
console.log(first.next().value.stack);
console.log(first.throw /* Resume through catch. */ ().value.stack);
const second = work();
second.next();
console.log(second.return().value.stack);
console.log((function* () { yield new Error("anonymous"); })()["next"]().value.stack);
Error.prepareStackTrace = (_, [, resume]) =>
  JSON.stringify([
    resume.getFunctionName(), resume.getMethodName(), resume.getTypeName(),
    resume.getFileName(), resume.getLineNumber(), resume.getPosition(),
    resume.toString(),
  ]);
console.log(work().next().value.stack);
