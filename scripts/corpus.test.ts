import assert from "node:assert/strict";
import { test } from "node:test";
import { classify, compare, summarize } from "./corpus.ts";
import type { Outcome } from "./lib.ts";

function outcome(fields: Partial<Outcome> = {}): Outcome {
  return { code: 0, signal: null, stdout: Buffer.alloc(0), stderr: Buffer.alloc(0), timedOut: false, truncated: false, ...fields };
}

test("distinguishes explicit compiler rejections from failures and interruptions", () => {
  const stderr = Buffer.from("input.js:1:2: error[TSL1002]: not supported yet: array literals\n");
  assert.deepEqual(classify(outcome({ code: 1, stderr }), "compile"), {
    category: "compile-unsupported", phase: "compile", construct: "array literals",
  });
  assert.equal(classify(outcome({ code: 2, stderr }), "compile")?.category, "fail");
  const panic = Buffer.from("thread 'main' panicked at driver.rs:101:3:\nassertion failed");
  assert.equal(classify(outcome({ code: 101, stderr: panic }), "compile")?.category, "crash");
  assert.equal(classify(outcome({ code: 1, stderr }), "node")?.category, "fail");
  assert.equal(classify(outcome({ code: null }), "native")?.category, "crash");
  assert.equal(classify(outcome({ code: null, timedOut: true }), "compile")?.category, "timeout");
  assert.equal(classify(outcome({ truncated: true }), "native")?.category, "fail");
});

test("compares streams byte for byte and checks process exit", () => {
  const stdout = Buffer.from([0xff]);
  const want = outcome({ stdout });
  assert.equal(compare(want, outcome({ stdout })).category, "pass");
  assert.equal(compare(want, outcome({ stdout: Buffer.from([0xfe]) })).detail,
    "stdout differs at line 1, byte offset 0 (zero-based):\n  - node   hex ff\n  + tsllvm hex fe");
  assert.equal(compare(want, outcome({ stdout, stderr: Buffer.from("warning") })).detail,
    'stderr differs at line 1, byte offset 0 (zero-based):\n  - node   <EOF>\n  + tsllvm "warning"');
  assert.equal(compare(want, outcome({ stdout, code: 1 })).detail, "exit status: Node 0, native 1");
});

test("counts blocked programs once and catches missing baseline entries", () => {
  const report = summarize([
    { id: "a", group: "CLI", category: "compile-unsupported", construct: "method calls" },
    { id: "b", group: "CLI", category: "compile-unsupported", construct: "method calls" },
    { id: "c", group: "CLI", category: "pass" },
    { id: "d", group: "CLI", category: "fail", phase: "node" },
  ], new Set(["a", "c", "removed"]));
  assert.deepEqual(report.unsupportedConstructs, [{ construct: "method calls", programs: ["a", "b"], count: 2 }]);
  assert.deepEqual(report.regressions, ["a", "removed"]);
  assert.deepEqual(report.oracleIssues, ["d"]);
  assert.deepEqual(report.passes, ["c"]);
});
