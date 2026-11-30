// difftest: compare-stderr
queueMicrotask(() => {
  throw 8;
});
