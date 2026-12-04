import mitt, { type Emitter } from "./src/index.ts";

type Events = { foo: string; bar?: number };
const emitter: Emitter<Events> = mitt<Events>();
const onFoo = (e: string) => console.log("foo", e);
emitter.on("foo", onFoo);
emitter.on("*", (type, e) => console.log("any", String(type), e));
emitter.emit("foo", "x");
emitter.emit("bar", 2);
emitter.off("foo", onFoo);
emitter.emit("foo", "y");
console.log(emitter.all.size, [...emitter.all.keys()].map(String).join(","));
