Error.stackTraceLimit = 1;

function capture(skip) {
  const target = {};
  Error.captureStackTrace(target, skip);
  return target.stack;
}

function caller(skip) {
  return capture(skip);
}

const skip = caller;
function invoke() {
  return caller(skip);
}
function unrelated() {}
console.log(invoke());
console.log(caller(unrelated));

function repeat(n) {
  if (n) return repeat(n - 1);
  return capture(repeat);
}
console.log(repeat(1));
