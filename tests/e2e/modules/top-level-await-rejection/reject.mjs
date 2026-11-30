import { failure } from "./reason.mjs";

console.log("reject");
await 0;
throw failure;
