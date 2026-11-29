// Listener order and removal during dispatch, as in a stream consumer.
const { EventEmitter } = require("node:events");
const emitter = new EventEmitter();
function audit(chunk) {
  console.log("audit", chunk);
}
emitter.on("data", function handle(chunk) {
  console.log("handle", chunk, this === emitter);
  emitter.off("data", audit);
});
emitter.once("data", chunk => console.log("first", chunk));
emitter.on("data", audit);
emitter.emit("data", "header");
emitter.emit("data", "body");
console.log("listeners", emitter.listenerCount("data"));
