import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { cpSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { test } from "node:test";
import { programs } from "./corpus-manifest.ts";
import { ROOT } from "./lib.ts";
import { inShard } from "./test262-suite.ts";
import { baselineUpdate, corpusPasses, test262Passes } from "./update-ratchet.ts";

const group = (id: string) => id.split("/")[0]!;

function writePartition(directory: string, index: number, revision: string, id: string, overrides = {}) {
  const folder = join(directory, `test262-exec-full-${index}`);
  const passes = inShard(`partition:${id}`, index, 32) ? [id] : [];
  mkdirSync(folder, { recursive: true });
  writeFileSync(join(folder, `test262-exec-1of1-part${index}of32.json`), JSON.stringify({
    revision, scope: `Shard 1/1 · Partition ${index}/32 · -O2`,
    totals: { pass: passes.length }, passes, regressions: [], ...overrides,
  }));
}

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
  const writeReport = (index: number, overrides = {}) => writePartition(directory, index, revision, id, overrides);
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

test("refresh reuses the tested proposal and can publish an eligible suite on its own", (t) => {
  const directory = mkdtempSync(join(tmpdir(), "tsllvm-publish-"));
  t.after(() => rmSync(directory, { recursive: true, force: true }));
  const checkout = join(directory, "checkout");
  const reports = join(directory, "reports");
  const remote = join(directory, "origin.git");
  const ghLog = join(directory, "gh.log");
  const git = (...args: string[]) => execFileSync("git", args, { cwd: checkout, encoding: "utf8" }).trim();
  mkdirSync(join(checkout, "conformance"), { recursive: true });
  cpSync(join(ROOT, "scripts"), join(checkout, "scripts"), { recursive: true });
  git("init", "--quiet", "--initial-branch=main");
  git("init", "--quiet", "--bare", remote);
  git("config", "user.name", "Ratchet test");
  git("config", "user.email", "ratchet@example.invalid");
  git("remote", "add", "origin", remote);
  const revision = "pinned-revision";
  const id = "language/example.js:strict";
  const testBaseline = "conformance/test262-exec.txt";
  writeFileSync(join(checkout, testBaseline), "# Test262 passes\n");
  writeFileSync(join(checkout, "conformance/corpus.txt"), "# Corpus passes\n");
  writeFileSync(join(checkout, "conformance/test262.revision"), revision + "\n");
  git("add", ".");
  git("commit", "--quiet", "-m", "Tested commit");
  const tested = git("rev-parse", "HEAD");
  writeFileSync(join(checkout, "README.md"), "Docs only\n");
  writeFileSync(join(checkout, "scripts/test262-exec.test.ts"), "// Test262 unit test change\n");
  writeFileSync(join(checkout, "scripts/corpus.test.ts"), "// Corpus unit test change\n");
  git("add", "README.md", "scripts/test262-exec.test.ts", "scripts/corpus.test.ts");
  git("commit", "--quiet", "-m", "Advance main");
  git("push", "--quiet", "origin", "main");
  git("checkout", "--quiet", "--detach", tested);

  for (let index = 1; index <= 32; index++) writePartition(reports, index, revision, id);
  mkdirSync(join(reports, "corpus"));
  writeFileSync(join(reports, "corpus", "corpus.json"), JSON.stringify({
    total: programs.length, passes: ["euclid"], totals: { pass: 1 }, oracleIssues: [], regressions: [],
  }));
  writeFileSync(ghLog, "");
  writeFileSync(join(directory, "gh"), `#!/usr/bin/env node
const fs = require("node:fs");
const args = process.argv.slice(2);
const log = process.env.RATCHET_GH_LOG;
const existing = fs.readFileSync(log, "utf8").includes('"POST"');
fs.appendFileSync(log, JSON.stringify(args) + "\\n");
if (args[2] === "GET" && existing) console.log(17);
`, { mode: 0o755 });
  const refresh = (...suites: string[]) => execFileSync(process.execPath, ["scripts/update-ratchet.ts", reports, ...suites], {
    cwd: checkout, encoding: "utf8", env: {
      ...process.env, PATH: `${directory}:${process.env.PATH}`, RATCHET_GH_LOG: ghLog,
      FORCE_COLOR: "1",
      GITHUB_REPOSITORY: "example/tsllvm", GITHUB_SERVER_URL: "https://github.example", GITHUB_RUN_ID: "42",
    },
  });
  refresh("test262", "corpus");
  const branch = "refs/heads/infra/test262-baseline";
  const proposal = git("ls-remote", "origin", branch).split("\t")[0]!;
  assert.equal(git("rev-parse", `${proposal}^`), tested);
  assert.match(git("show", `${proposal}:${testBaseline}`), /language\/example\.js:strict/);
  assert.match(git("show", `${proposal}:conformance/corpus.txt`), /euclid/);
  refresh("test262", "corpus");
  assert.equal(git("ls-remote", "origin", branch).split("\t")[0], proposal);
  const published = readFileSync(ghLog, "utf8");
  assert.match(published, /"POST"/);
  assert.match(published, /"PATCH","repos\/example\/tsllvm\/pulls\/17"/);
  assert.match(published, /"workflow","run","ci.yml"/);

  git("checkout", "--quiet", "--force", "main");
  writeFileSync(join(checkout, "conformance/test262.revision"), "new-revision\n");
  git("commit", "--quiet", "-am", "Change suite inputs");
  git("push", "--quiet", "origin", "main");
  git("checkout", "--quiet", "--detach", tested);
  assert.match(refresh("test262"), /Test262 execution: ratchet inputs changed on main/);
  assert.equal(readFileSync(ghLog, "utf8"), published);

  rmSync(join(reports, "test262-exec-full-1"), { recursive: true });
  refresh("corpus");
  const corpusProposal = git("ls-remote", "origin", branch).split("\t")[0]!;
  assert.equal(git("rev-parse", `${corpusProposal}^`), tested);
  assert.equal(git("diff", "--name-only", tested, corpusProposal), "conformance/corpus.txt");
  assert.match(readFileSync(ghLog, "utf8").slice(published.length), /Real-world corpus/);
});
