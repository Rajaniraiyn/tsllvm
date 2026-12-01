// difftest: compare-stderr
process.on("uncaughtExceptionMonitor", (reason, origin) => {
  try {
    throw "nested";
  } catch (nested) {
    console.log(origin, reason, nested);
  }
});
setTimeout(() => {
  throw 7;
}, 0);
