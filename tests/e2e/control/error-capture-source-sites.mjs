Error.stackTraceLimit = 3;
const capture = Error.captureStackTrace;

function leaf(target) {
  /* 😺 */ capture(target);
}

function middle() {
  const target = {};
  leaf(...[target]);
  return target.stack;
}

try {
  (() => { throw 1; })();
} catch {}
console.log(middle());
