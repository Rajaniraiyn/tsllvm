import "./leaf.mjs";

export let value = "initial";
console.log("cycle");
await 0;
value = "ready";
console.log("cycle finished");
