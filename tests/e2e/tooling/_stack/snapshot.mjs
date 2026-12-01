function capture(target) {
  Error.captureStackTrace(target);
}
Error.stackTraceLimit = 2;
const target = { message: "before" };
capture(target);
Error.stackTraceLimit = 0;
target.message = "after";
console.log(target.stack);
target.message = "ignored";
console.log(target.stack);
target.stack = "override";
console.log(target.stack);
