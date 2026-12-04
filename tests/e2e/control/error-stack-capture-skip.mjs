Error.stackTraceLimit = 1;
function capture(skip) {
  const target = {};
  Error.captureStackTrace(target, skip);
  return target.stack;
}
function make() {
  // A strict tail call records no frame, so keep wrapper's call out of tail position.
  return function wrapper(skip) { const stack = capture(skip); return stack; };
}
const first = make();
const second = make();
console.log(first(first));
console.log(first(second));
console.log(first(first.bind(null)));
