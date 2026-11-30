// difftest: compare-stderr
setTimeout(() => {
  throw 7;
}, 0);
