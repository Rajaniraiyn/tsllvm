import assert from "node:assert/strict";
import { mkdirSync, mkdtempSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { test } from "node:test";
import { programs } from "./corpus-manifest.ts";
import { inShard } from "./test262-suite.ts";
import { baselineUpdate, corpusPasses, test262Passes } from "./update-ratchet.ts";

const group = (id: string) => id.split("/")[0]!;

test("baseline gains are sorted and grouped against the previous pass set", () => {
  const baseline = "# passing IDs\r\nbuilt-ins/base.js:strict\r\n";
  const passes = new Set(["language/b.js:strict", "built-ins/base.js:strict",
    "language/a.js:sloppy", "annexB/c.js:strict"]);
  assert.deepEqual(baselineUpdate(baseline, passes, group), {
    contents: "# passing IDs\nannexB/c.js:strict\nbuilt-ins/base.js:strict\nlanguage/a.js:sloppy\nlanguage/b.js:strict\n",
    summary: "1 → 4 passing (+3)\n\n- language (+2)\n- annexB (+1)",
  });
  const unchanged = new Set(["built-ins/base.js:strict"]);
  assert.equal(baselineUpdate(baseline, unchanged, group), undefined);
  assert.throws(() => baselineUpdate(baseline, new Set(["language/new.js:strict"]), group),
    /Missing previously passing IDs: built-ins\/base.js:strict/);
});

test("Test262 refresh requires all full, fresh, regression-free reports", (t) => {
  const directory = mkdtempSync(join(tmpdir(), "tsllvm-ratchet-"));
  t.after(() => rmSync(directory, { recursive: true, force: true }));
  const revision = "expected revision";
  const id = "language/example.js:strict";
  const writeReport = (index: number, overrides = {}) => {
    const folder = join(directory, `test262-exec-full-${index}`);
    const passes = inShard(`partition:${id}`, index, 32) ? [id] : [];
    mkdirSync(folder, { recursive: true });
    writeFileSync(join(folder, `test262-exec-1of1-part${index}of32.json`), JSON.stringify({
      revision, scope: `Shard 1/1 · Partition ${index}/32 · -O2`,
      totals: { pass: passes.length }, passes, regressions: [], ...overrides,
    }));
  };
  for (let index = 1; index < 32; index++) writeReport(index);
  assert.throws(() => test262Passes(directory, revision), { code: "ENOENT" });
  writeReport(32, { scope: "Shard 1/64 · Partition 32/32 · -O2" });
  assert.throws(() => test262Passes(directory, revision), /expected a full partition/);
  writeReport(32, { revision: "old revision" });
  assert.throws(() => test262Passes(directory, revision), /expected a full partition/);
  writeReport(32, { regressions: ["language/old.js:strict"] });
  assert.throws(() => test262Passes(directory, revision), /invalid or regressed report/);
  const misassigned = inShard(`partition:${id}`, 32, 32) ? 31 : 32;
  writeReport(32);
  writeReport(misassigned, { totals: { pass: 1 }, passes: [id] });
  assert.throws(() => test262Passes(directory, revision), /invalid or duplicate passing ID/);
  writeReport(misassigned);
  assert.deepEqual(test262Passes(directory, revision), new Set([id]));
});

test("corpus refresh requires a full comparison against Node for known programs", () => {
  const passes = ["euclid"];
  const report = { total: programs.length, totals: { pass: 1 }, passes, oracleIssues: [], regressions: [] };
  assert.deepEqual(corpusPasses(report), new Set(passes));
  assert.throws(() => corpusPasses({ ...report, total: 1 }), /incomplete or has Node oracle failures/);
  assert.throws(() => corpusPasses({ ...report, oracleIssues: ["cli-options"] }), /Node oracle failures/);
  assert.throws(() => corpusPasses({ ...report, passes: ["unknown-program"] }), /invalid or duplicate passing ID/);
  assert.throws(() => corpusPasses({ ...report, regressions: ["console-wrapper"] }), /regressed report/);
});
