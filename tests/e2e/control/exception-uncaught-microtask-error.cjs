// difftest: compare-stderr
queueMicrotask(() => {
  throw new Error("queued error");
});
