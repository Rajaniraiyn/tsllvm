import type { Hash } from "node:crypto";
import { copyFileSync, linkSync, mkdirSync, readFileSync, renameSync, symlinkSync } from "node:fs";
import { basename, dirname, join } from "node:path";
import type { Outcome } from "./lib.ts";
import type { Meta } from "./test262-meta.ts";

export const categories = ["pass", "fail", "compile-unsupported", "crash", "timeout"] as const;
export type Result = { category: (typeof categories)[number]; detail?: string };

// Provide an identifier for concatenated harness code and the host property
// for tests that look it up on the realm.
const printHook = `Object.defineProperty(globalThis, "print", {
  value: function print(message) { console.log(String(message)); },
  writable: true,
  configurable: true
});
const print = message => (0, globalThis.print)(message);`;

// asyncHelpers.js detects async mode through an own property. A concatenated
// top-level declaration alone cannot supply that property in modules.
const publishDone = `if (!Object.prototype.hasOwnProperty.call(globalThis, "$DONE")) {
  Object.defineProperty(globalThis, "$DONE", {
    value: $DONE,
    writable: true,
    configurable: true
  });
}`;

export function programFor(
  source: string,
  meta: Meta,
  strict: boolean,
  harness: (name: string) => string,
): string {
  if (meta.flags.has("raw")) return source;
  const files = new Set(["assert.js", "sta.js"]);
  const parts = [...files].map(harness);
  if (meta.flags.has("async")) {
    parts.push(printHook, harness("doneprintHandle.js"), publishDone);
    files.add("doneprintHandle.js");
  }
  for (const file of meta.includes) {
    if (!files.has(file)) parts.push(harness(file));
    files.add(file);
  }
  if (strict) parts.unshift('"use strict";');
  parts.push(source);
  return parts.join("\n;\n");
}

export function isFixture(path: string) {
  return basename(path).includes("_FIXTURE");
}

export function stageSources(
  testDir: string, work: string, sources: readonly string[], anchor: Hash, includeModuleSources: boolean,
) {
  for (const source of sources) {
    const fixture = isFixture(source);
    if (!fixture && !includeModuleSources) continue;
    const original = join(testDir, source);
    anchor.update(source).update("\0").update(readFileSync(original)).update("\0");
    for (const mode of fixture ? ["sloppy", "strict", "module"] : ["module"]) {
      const staged = join(work, mode, source);
      mkdirSync(dirname(staged), { recursive: true });
      // Keep canonical paths in the staged tree and share immutable source bytes.
      try {
        linkSync(original, staged);
      } catch (error) {
        if ((error as NodeJS.ErrnoException).code !== "EXDEV") throw error;
        copyFileSync(original, staged);
      }
    }
  }
}

export async function withModuleEntry<T>(entry: string, alias: string, build: () => Promise<T>): Promise<T> {
  const original = `${alias}.tsllvm-original`;
  renameSync(alias, original);
  try {
    symlinkSync(basename(entry), alias);
    return await build();
  } finally {
    renameSync(original, alias);
  }
}

function interrupted(out: Outcome, phase: string): Result | undefined {
  if (out.timedOut) return { category: "timeout", detail: phase };
  if (out.code === null) return { category: "crash", detail: phase };
  if (out.truncated) return { category: "fail", detail: `${phase} output exceeded the limit` };
}

/** Remove the driver record before interpreting a compiler diagnostic. */
export function takeCompileTimings(out: Outcome): Record<string, number> | undefined {
  const stderr = out.stderr.toString();
  const match = /^tsllvm-time-ns: (\{[^\n]*\})\r?\n/m.exec(stderr);
  if (!match) return;
  out.stderr = Buffer.from(stderr.slice(0, match.index) + stderr.slice(match.index + match[0].length));
  return JSON.parse(match[1]!);
}

export function compileResult(out: Outcome, meta: Meta): Result | undefined {
  const failed = interrupted(out, "compile");
  if (failed) return failed;
  const stderr = out.stderr.toString();
  if (out.code === 1) {
    const unsupported = /^.*:\d+:\d+: (?:error\[TSL1002\]: )?not supported yet: (.+)$/m.exec(stderr)?.[1];
    if (unsupported) return { category: "compile-unsupported", detail: unsupported };

    // Resolution must be identified separately from parse, codegen and linker errors.
    const resolutionType = /^ResolutionError: (\w+):/m.exec(stderr)?.[1];
    if (meta.negativePhase === "resolution" && resolutionType && resolutionType === meta.negativeType)
      return { category: "pass" };
  }
  if (out.code !== 0) return { category: "fail", detail: stderr.trim() || `compiler exited ${out.code}` };
  if (meta.negativePhase === "resolution")
    return { category: "fail", detail: `expected resolution ${meta.negativeType}` };
}

export function runtimeResult(out: Outcome, meta: Meta): Result {
  const failed = interrupted(out, "runtime");
  if (failed) return failed;
  const stderr = out.stderr.toString();
  if (meta.negativePhase === "runtime") {
    // The harness constructs a plain Test262Error instance, so the
    // uncaught formatter prints its object representation.
    const type = /^Uncaught (\w+):/.exec(stderr)?.[1]
      ?? /^Uncaught (Test262Error) \{/.exec(stderr)?.[1];
    if (out.code === 1 && type && type === meta.negativeType) return { category: "pass" };
    return { category: "fail", detail: `expected runtime ${meta.negativeType}, got ${stderr.trim() || `exit ${out.code}`}` };
  }
  if (out.code !== 0) return { category: "fail", detail: stderr.trim() || `program exited ${out.code}` };
  if (meta.flags.has("async")) {
    const lines = out.stdout.toString().split(/\r?\n/);
    const error = lines.find((line) => line.startsWith("Test262:AsyncTestFailure:"));
    if (error) return { category: "fail", detail: error };
    if (!lines.includes("Test262:AsyncTestComplete"))
      return { category: "timeout", detail: "process exited without async completion" };
  }
  return { category: "pass" };
}
