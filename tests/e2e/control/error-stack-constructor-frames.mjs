Error.stackTraceLimit = 1;
Error.prepareStackTrace = (_, sites) => sites[0];

function Maker() {
  const target = {};
  Error.captureStackTrace(target);
  return target;
}

const constructed = new Maker().stack;
const called = Maker().stack;
console.log(constructed.isConstructor(), constructed.toString());
console.log(called.isConstructor(), called.toString());
