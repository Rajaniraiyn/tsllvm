// difftest: compare-stderr
setTimeout(() => {
  throw new TypeError("later");
}, 0);
