Error.stackTraceLimit = 1;
function capture(skip) {
  const target = {};
  Error.captureStackTrace(target, skip);
  return target.stack;
}
function make() {
  return function wrapper(skip) { return capture(skip); };
}
const first = make();
const second = make();
console.log(first(first));
console.log(first(second));
console.log(first(first.bind(null)));
