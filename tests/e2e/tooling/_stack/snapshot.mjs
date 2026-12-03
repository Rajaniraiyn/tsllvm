function capture(target) {
  Error.captureStackTrace(target);
}
function caller(target) { capture(target); }
Error.stackTraceLimit = 2;
const target = { message: "before" };
caller(target);
Error.stackTraceLimit = 0;
target.message = "after";
console.log(target.stack);
target.message = "ignored";
console.log(target.stack);
target.stack = "override";
console.log(target.stack);
Error.captureStackTrace(target);
console.log(target.stack);
