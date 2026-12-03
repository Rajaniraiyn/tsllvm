Error.stackTraceLimit = 1;

function capture(skip) {
  const target = {};
  Error.captureStackTrace(target, skip);
  return target.stack;
}

// Results are bound before returning: a strict tail call would drop the
// caller's frame, and Node has no proper tail calls.
function caller(skip) {
  const stack = capture(skip);
  return stack;
}

const skip = caller;
function invoke() {
  const stack = caller(skip);
  return stack;
}
function unrelated() {}
console.log(invoke());
console.log(caller(unrelated));

function repeat(n) {
  const stack = n ? repeat(n - 1) : capture(repeat);
  return stack;
}
console.log(repeat(1));
