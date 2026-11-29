// difftest: compare-stderr
(async () => {
  await 0;
  throw "fatal rejection";
})();
