import { value } from "./cycle.mjs";
import "./sibling.mjs";

console.log("entry", value);
for await (const item of [Promise.resolve("first"), "second"]) {
  console.log("loop", item);
  break;
}
console.log("done");
