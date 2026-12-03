// difftest: compare-stderr
queueMicrotask(() => {
  const reason = [1, , 3];
  reason.push(reason);
  throw reason;
});
