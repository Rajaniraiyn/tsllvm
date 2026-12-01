// difftest: compare-stderr
const { EventEmitter } = require("node:events");
const emitter = new EventEmitter({ captureRejections: true });

emitter.on("work", () => Promise.reject("rejected"));
emitter.on("error", (reason) => {
  console.log(reason);
  throw 11;
});
emitter.emit("work");
