// difftest: compare-stderr
import process from "node:process";
import "./callbacks.mjs";
import "./plain.mjs";
import "./iterator.mjs";

console.log("entry body should not run", process.exitCode);
