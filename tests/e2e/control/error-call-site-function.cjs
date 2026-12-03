Error.stackTraceLimit = 3;
Error.prepareStackTrace = (_, sites) => sites;

function capture() {
  const target = {};
  Error.captureStackTrace(target);
  return target.stack;
}
function strict() {
  "use strict";
  // Not a tail call: a proper tail call would drop this frame.
  const stack = capture();
  return stack;
}
function outer(action) {
  return action();
}

const ordinary = outer(capture);
console.log(ordinary[0].getFunction() === capture);
console.log(ordinary[1].getFunction() === outer);
const receiver = {};
const method = capture.call(receiver);
console.log(method[0].getThis() === receiver);
const censored = outer(strict);
console.log(censored[0].getFunction() === capture);
console.log(censored[1].getFunction(), censored[2].getFunction());
console.log(censored[1].getThis(), censored[2].getThis());
