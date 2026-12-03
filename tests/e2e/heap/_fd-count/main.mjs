import {
  closeSync, fstatSync, openSync, readdirSync, readFileSync, writeFileSync,
} from "node:fs";
import { access, readFile, writeFile } from "node:fs/promises";

function descriptors() {
  const result = new Map();
  for (const entry of readdirSync("/proc/self/fd")) {
    const fd = Number(entry);
    try {
      const info = fstatSync(fd, { bigint: true });
      result.set(fd, info.dev + ":" + info.ino);
    } catch (error) {
      // The directory enumeration can list its own, already closed fd.
      if (error.code !== "EBADF") throw error;
    }
  }
  return result;
}

// Initialize the async host with a call that doesn't open a file descriptor.
await access(".");
const baseline = descriptors();
function extraDescriptors() {
  const extra = [];
  for (const [fd, identity] of descriptors()) {
    if (baseline.get(fd) !== identity) extra.push(fd);
  }
  return extra;
}
function report(stage, extra) {
  if (extra.length) {
    console.error(stage + ": unexpectedly open descriptors " + extra.join(", "));
    process.exitCode = 1;
  } else {
    console.log(stage + ": descriptor count returned to baseline");
  }
}

let idle;
process.once("beforeExit", () => { idle = extraDescriptors(); });
process.once("exit", () => {
  // On Node, writing diagnostics can initialize stdio's own descriptors.
  const exit = extraDescriptors();
  report("idle", idle);
  report("exit", exit);
});

const path = "./payload";
for (let i = 0; i < 16; ++i) {
  writeFileSync(path, "sync");
  if (readFileSync(path, "utf8") !== "sync") throw new Error("sync IO failed");
  await writeFile(path, "async", { flush: true });
  if (await readFile(path, "utf8") !== "async") throw new Error("async IO failed");
  try {
    await readFile(".");
    throw new Error("directory read succeeded");
  } catch (error) {
    if (error.code !== "EISDIR") throw error;
  }
}

const fd = openSync(path, "r");
if (process.argv[2] !== "leak") closeSync(fd);
