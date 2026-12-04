const EventEmitter = require("eventemitter3");
const e = new EventEmitter();
const ctx = { name: "ctx" };
e.on("data", function (a, b) { console.log("on", a, b, this.name); }, ctx);
e.once("data", (a) => console.log("once", a));
e.on("end", () => console.log("end"));
console.log(e.emit("data", 1, 2), e.emit("data", 3), e.listenerCount("data"), e.eventNames());
e.removeAllListeners("data");
console.log(e.emit("data"), e.emit("end"), e.listeners("end").length);
