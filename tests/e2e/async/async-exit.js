process.exitCode = 2;
process.on("exit", status => {
  console.log("exit", status);
  process.nextTick(() => console.log("unreachable tick"));
  queueMicrotask(() => {
    console.log("exit job");
    process.exitCode = 3;
  });
});
