const emit = process.emit;
process.emit = function (event, value, promise) {
  if (event === "unhandledRejection") console.log("emit observed");
  return emit.call(this, event, value, promise);
};
const early = Promise.reject("early");
queueMicrotask(() => early.catch(reason => console.log("early", reason)));
let late;
process.on("unhandledRejection", (reason, promise) => {
  console.log("reported", reason, late === promise);
  setImmediate(() => promise.catch(value => console.log("late", value)));
});
process.on("rejectionHandled", promise => console.log("handled", late === promise));
late = Promise.reject("late");
process.once("beforeExit", code => {
  console.log("before exit", code);
  setImmediate(() => console.log("restart"));
});
process.on("exit", code => {
  console.log("exit", code);
  process.nextTick(() => console.log("unreachable tick"));
  queueMicrotask(() => console.log("exit job"));
});
