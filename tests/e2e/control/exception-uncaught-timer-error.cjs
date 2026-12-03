// difftest: compare-stderr
Error.stackTraceLimit = 0;
setTimeout(() => {
  throw new TypeError("later");
}, 0);
