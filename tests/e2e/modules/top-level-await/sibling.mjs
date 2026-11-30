import process from "node:process";
import "./leaf.mjs";

console.log("sibling");
queueMicrotask(() => console.log("microtask"));
process.nextTick(() => console.log("tick"));
