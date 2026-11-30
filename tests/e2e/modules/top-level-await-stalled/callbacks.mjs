import process from "node:process";

process.exitCode = 0;
process.on("beforeExit", () => console.log("before", process.exitCode));
process.on("exit", () => console.log("exit", process.exitCode));
