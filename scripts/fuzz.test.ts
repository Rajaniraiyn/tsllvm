import assert from "node:assert/strict";
import { mkdirSync, mkdtempSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import test from "node:test";
import { compare, nodeEnv } from "./differential.ts";
import { fixtureEntries } from "./e2e-fixtures.ts";
import { fuzzTimezone, generate, generateNegative, reduce, render, stdoutWitness, type Program } from "./fuzz-program.ts";
import { run, type Outcome } from "./lib.ts";

test("seeded sources replay with bounded, valid Node executions", async (t) => {
  const dir = mkdtempSync(join(tmpdir(), "tsllvm-fuzz-test-"));
  t.after(() => rmSync(dir, { recursive: true, force: true }));
  const file = join(dir, "input.js");
  const replay = async (source: string) => {
    writeFileSync(file, source);
    return run([process.execPath, file], { env: { ...nodeEnv, TZ: fuzzTimezone }, timeoutMs: 3000 });
  };
  const source = render(generate(1592639710));
  assert.equal(source, render(generate(1592639710)));
  assert.notEqual(source, render(generate(1592639711)));
  const got = await replay(source);
  assert.equal(got.code, 0, got.stderr.toString());
  assert.match(got.stdout.toString(), /async result/);
  for (const name of ["number", "string", "closure", "descriptor", "class", "generator return",
    "completion", "date", "json", "math", "map", "set", "view", "regex"])
    assert.match(got.stdout.toString(), new RegExp(`^${name} `, "m"));

  const thrown = await replay(render(generateNegative(1)));
  assert.equal(thrown.code, 1);
  assert.match(thrown.stderr.toString(), /^RangeError: fuzz$/m);
  assert.equal(thrown.stdout.toString(), "before uncaught 1\n");
});

test("reduction keeps declaration dependencies and drops unrelated statements", async () => {
  const reduced = await reduce(generate(1592639710), async (candidate) => {
    const source = render(candidate);
    if (!source.includes('console.log("descriptor"')) return false;
    assert.match(source, /const object =/);
    assert.match(source, /const read =/);
    assert.match(source, /Object.defineProperty/);
    assert.match(source, /Object.freeze/);
    return true;
  }, () => true);
  assert.equal(reduced.length, 1);
  assert.equal(reduced[0]!.length, 5);
  assert.doesNotMatch(render(reduced), /console.log\("shape"/);
});

test("reduction keeps the original mismatching stdout record", async () => {
  const program: Program = ["unrelated", "original", "different"].map((source) => [{ source, needs: [] }]);
  const witness = (candidate: Program) => {
    const lines = candidate.flat().map((statement) => statement.source);
    const expected = Buffer.from(lines.map((line) => `${line}: ok\n`).join(""));
    const actual = Buffer.from(lines.map((line) => `${line}: ${line === "unrelated" ? "ok" : "wrong"}\n`).join(""));
    return stdoutWitness(expected, actual);
  };
  const original = witness(program);
  const reduced = await reduce(program, async (candidate) => witness(candidate) === original, () => true);
  assert.deepEqual(reduced, [program[1]]);
  assert.equal(stdoutWitness(Buffer.from([0xfe]), Buffer.from([0xff])), "fe:ff");
  assert.equal(stdoutWitness(Buffer.from("a\n"), Buffer.from("a\nb\n")), ":620a");
});

test("comparison preserves bytes, error classes, and process termination", () => {
  const outcome = (fields: Partial<Outcome> = {}): Outcome => ({
    code: 0, signal: null, stdout: Buffer.alloc(0), stderr: Buffer.alloc(0),
    timedOut: false, truncated: false, ...fields,
  });
  const error = outcome({ code: 1, stderr: Buffer.from('input.js:1\nthrow new Error("x")\n^\n\nError: x\n') });
  const native = outcome({ code: 1, stderr: Buffer.from("Uncaught Error: y\n") });
  assert.deepEqual(compare(error, native), {
    node: "exit 1 (Error)", native: "exit 1 (Error)", interrupted: false, stdoutDiffers: false,
  });
  assert.equal(compare(error, { ...native, stderr: Buffer.from("Uncaught TypeError: x\n") }).native,
    "exit 1 (TypeError)");
  assert.equal(compare(outcome({ stdout: Buffer.from([0xfe]) }), outcome({ stdout: Buffer.from([0xff]) })).stdoutDiffers, true);
  assert.equal(compare(outcome(), outcome({ code: null, signal: "SIGSEGV" })).native, "SIGSEGV");
  assert.equal(compare(outcome(), outcome({ code: null, signal: "SIGKILL", timedOut: true })).native, "timeout");
});

test("difftest discovers nested standalone and package entries", (t) => {
  const dir = mkdtempSync(join(tmpdir(), "tsllvm-fixtures-test-"));
  t.after(() => rmSync(dir, { recursive: true, force: true }));
  for (const name of ["arrays/standalone.js", "modules/package/main.mjs", "modules/package/sibling.js",
    "modules/_diagnostics/negative.js", "modules/package/nested/helper.ts", "tooling/hints.ts"]) {
    const path = join(dir, name);
    mkdirSync(join(path, ".."), { recursive: true });
    writeFileSync(path, "");
  }
  const entries = ["arrays/standalone.js", "modules/package/main.mjs", "tooling/hints.ts"];
  assert.deepEqual(fixtureEntries(dir), entries.map((name) => join(dir, name)));
  assert.deepEqual(fixtureEntries(join(dir, "modules")), [join(dir, entries[1]!)]);
  const main = join(dir, "modules/package/main.cjs");
  writeFileSync(main, "");
  assert.throws(() => fixtureEntries(dir), /expected one main entry/);
});
