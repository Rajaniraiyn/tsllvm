import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import { join } from "node:path";
import { test } from "node:test";
import { ROOT } from "./lib.ts";
import { assign, blockerKey, classifyCompile, compareRuns, measure } from "./project-survey.ts";
import { projects } from "./project-survey-manifest.ts";

const measured = (fields: Partial<Parameters<typeof classifyCompile>[0]>) =>
  ({ code: 0, signal: null, stdout: "", stderr: "", timedOut: false, killed: false, ...fields });

test("classifies compiler outcomes", () => {
  assert.deepEqual(classifyCompile(measured({ timedOut: true, code: 137 })), { status: "timeout" });
  assert.equal(classifyCompile(measured({ killed: true, code: 137 })).status, "memory");
  assert.equal(classifyCompile(measured({ code: 101, stderr: "thread 'main' panicked at src/x.rs:1:2" })).status, "crash");
  const api = classifyCompile(measured({
    code: 1, stderr: '/w/a/node_modules/commander/lib/command.js:1:20: error[TSL1002]: not supported yet: built-in module "node:child_process"\n',
  }));
  assert.equal(api.status, "node-api");
  assert.equal(blockerKey(api.diagnostic!), 'not supported yet: built-in module "node:child_process"');
  assert.equal(classifyCompile(measured({ code: 1, stderr: "x.js:3:4: error[TSL1002]: not supported yet: class field decorators" })).status, "unsupported");
  assert.equal(classifyCompile(measured({ code: 1, stderr: "error: linker failed" })).status, "compiler-error");
});

test("compares runs on streams and status", () => {
  assert.equal(compareRuns(measured({ stdout: "a\n" }), measured({ stdout: "a\n" })).status, "match");
  assert.match(compareRuns(measured({ stdout: "a\nb\n" }), measured({ stdout: "a\nc\n" })).difference!, /stdout line 2/);
  assert.equal(compareRuns(measured({}), measured({ code: 139 })).status, "crash");
  assert.equal(compareRuns(measured({}), measured({ code: 2 })).status, "mismatch");
});

test("every project has a driver and a lock entry, and shards cover each once", async () => {
  const lock = JSON.parse(await readFile(join(ROOT, "conformance/project-survey/lock.json"), "utf8"));
  for (const project of projects) {
    await readFile(join(ROOT, "conformance/project-survey/drivers", project.driver));
    if (project.npm) assert.ok(lock.npm[project.id]?.length, `${project.id} is locked`);
    if (project.github) assert.ok(lock.github[project.id], `${project.id} is locked`);
  }
  assert.equal(new Set(projects.map(({ id }) => id)).size, projects.length);
  const shards = assign(projects, 8);
  assert.deepEqual(shards.flat().map(({ id }) => id).sort(), projects.map(({ id }) => id).sort());
  assert.ok(shards.every((shard) => shard.filter(({ stretch }) => stretch).length <= 1));
});

test("measures wall time, CPU time and exit status, and enforces the timeout", async () => {
  const opts = { cwd: ROOT, env: { PATH: process.env.PATH ?? "/usr/bin:/bin" }, seconds: 1, memory: "256M" };
  const quick = await measure(["sh", "-c", "sleep 0.05; echo out; exit 3"], opts);
  assert.equal(quick.code, 3);
  assert.equal(quick.stdout, "out\n");
  assert.ok(quick.wallS! >= 0.05 && quick.wallS! < 0.9, `wall ${quick.wallS}`);
  assert.ok(quick.cpuS !== undefined && quick.cpuS < 0.5);
  const slow = await measure(["sleep", "5"], opts);
  assert.ok(slow.timedOut && !slow.killed);
});
