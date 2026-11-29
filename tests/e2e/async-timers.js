const cancelled = setImmediate(() => console.log("unreachable immediate"));
setImmediate(function (label) {
  console.log(label, this.hasRef());
  setImmediate(() => console.log("nested immediate"));
  process.nextTick(() => console.log("immediate tick"));
  queueMicrotask(() => console.log("immediate job"));
  const skip = setTimeout(() => console.log("unreachable timeout"), 1);
  clearTimeout(+skip);
  setImmediate(() => {
    let counter = 0;
    const handle = setInterval(function (value) {
      console.log(value, ++counter, this === handle);
      if (counter === 2) {
        clearInterval(handle);
        cancelDuringCheckpoint();
      }
    }, 5, "interval");
    setTimeout(() => console.log("same delay timer"), 5);
  });
}, "immediate one");
clearImmediate(cancelled);
setImmediate(() => console.log("immediate two"));
const forgotten = setTimeout(() => console.log("unreachable unref"), 10000);
console.log(forgotten.unref() === forgotten, forgotten.hasRef());

function cancelDuringCheckpoint() {
  const first = setTimeout(() => {
    console.log("cancel in timer checkpoint");
    queueMicrotask(() => clearTimeout(second));
  }, 5);
  const second = setTimeout(() => console.log("unreachable due timer"), 5);
  console.log("timers active", first.hasRef(), second.hasRef());
}
