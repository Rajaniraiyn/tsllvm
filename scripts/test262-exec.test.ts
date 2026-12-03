import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { createHash } from "node:crypto";
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { test } from "node:test";
import { ROOT, type Outcome } from "./lib.ts";
import {
  compileResult, programFor, runtimeResult, stageSources, takeCompileTimings, temporalObserverHarness,
  withModuleEntry,
} from "./test262-exec-case.ts";
import { summarize } from "./test262-exec-report.ts";
import { parseMeta } from "./test262-meta.ts";
import { variants } from "./test262-suite.ts";

function outcome(code: number | null, { stdout = "", stderr = "", timedOut = false } = {}): Outcome {
  return { code, signal: null, stdout: Buffer.from(stdout), stderr: Buffer.from(stderr), timedOut, truncated: false };
}

test("assembles harness files in evaluation order and preserves raw source", () => {
  const source = '// prelude\n/*---\nflags: [onlyStrict, async]\nincludes:\n  - a.js\n  - dir/b.js\n---*/\nx();';
  const meta = parseMeta(source);
  assert.deepEqual(variants(meta).map(([mode]) => mode), ["strict"]);
  const program = programFor(source, meta, true, String);
  assert.match(program, /^"use strict";\n;\nassert\.js\n;\nsta\.js\n;\nObject\.defineProperty\(globalThis, "print"/);
  assert.match(program, /doneprintHandle\.js\n;\nif \(!Object\.prototype\.hasOwnProperty\.call\(globalThis, "\$DONE"\)\)/);
  assert.ok(program.endsWith(["a.js", "dir/b.js", source].join("\n;\n")));
  const raw = "#!hashbang\r\n/*---\r\nflags: [module, raw]\r\n---*/\r\n";
  assert.deepEqual(variants(parseMeta(raw)), [["module", { module: true, strict: false }]]);
  assert.equal(programFor(raw, parseMeta(raw), false, () => assert.fail("raw loaded a harness")), raw);
  assert.deepEqual(variants(parseMeta("/*---\nflags: [noStrict]\n---*/")).map(([mode]) => mode), ["sloppy"]);
  assert.deepEqual(variants(parseMeta("")).map(([mode]) => mode), ["sloppy", "strict"]);
});

test("projects the pinned property observers only for the reviewed suite directories", () => {
  const revision = "4e4505c343d64b3c25da2338f2594504b0728594";
  const prelude = "function formatPropertyName(key) { return String(key); }\n";
  const observers = [
    "  observeProperty() {},\n  observeMethod() {},\n",
    "  propertyBagObserver() {},\n  toPrimitiveObserver() {},\n",
  ];
  const source = prelude + 'const SKIP_SYMBOL = Symbol("Skip");\nvar TemporalHelpers = {\n' +
    "  checkDuration() { return Temporal.Duration; },\n" + observers[0] +
    "  /*\n   * Used for substituteMethod\n   */\n  substituteMethod() {},\n" + observers[1] +
    "  /*\n   * An object containing further methods\n   */\n  ISO: {},\n};\n";
  const observer = prelude + "var TemporalHelpers = {\n" + observers.join("") + "};\n";
  const arrayCase = "built-ins/Array/fromAsync/asyncitems-arraylike-promise.js";
  assert.equal(temporalObserverHarness(source, arrayCase, revision), observer);
  assert.equal(temporalObserverHarness(source, "built-ins/Iterator/from/get-return-method-when-call-return.js", revision), observer);
  assert.equal(temporalObserverHarness(source, "built-ins/Temporal/Duration/prototype/add/basic.js", revision), source);
  assert.equal(temporalObserverHarness(source, arrayCase, "next suite revision"), source);
});

test("stages cyclic Test262 fixtures through an ordinary module", async (t) => {
  const fixtures = join(ROOT, "tests/e2e/modules/test262-fixture-cycle");
  const work = mkdtempSync(join(tmpdir(), "test262-fixture-cycle-"));
  try {
    stageSources(fixtures, work, ["main.js", "peer_FIXTURE.js", "sibling.js", "support.js"], createHash("sha256"), true);
    const compiler = process.env.TSLLVM_TEST262_FIXTURE_COMPILER;
    const source = readFileSync(join(fixtures, "main.js"), "utf8");
    const entry = join(work, "module", "main.mjs");
    const alias = join(work, "module", "main.js");
    writeFileSync(entry, programFor(source, parseMeta(source), false, name =>
      name === "assert.js" ? 'function fixtureHarness() { return "staged harness"; }' : ""));
    await withModuleEntry(entry, alias, async () => {
      const expected = execFileSync(process.execPath, [entry], { encoding: "utf8" });
      assert.equal(expected, "staged harness\n");

      if (compiler) {
        const executable = join(work, "main");
        execFileSync(compiler, ["build", entry, "--test262-host", "-O0", "-o", executable]);
        assert.equal(execFileSync(executable, { encoding: "utf8" }), expected);
      }
    });
    assert.equal(readFileSync(alias, "utf8"), source);
    const failure = new Error("build failed");
    await assert.rejects(withModuleEntry(entry, alias, async () => { throw failure; }), failure);
    assert.equal(readFileSync(alias, "utf8"), source);
    await t.test("checks indirect exports after resolving the raw companion", async () => {
      const siblingAlias = join(work, "module", "sibling.js");
      const siblingEntry = `${siblingAlias}.tsllvm-entry.mjs`;
      writeFileSync(siblingEntry, readFileSync(siblingAlias), { flag: "wx" });
      await withModuleEntry(siblingEntry, siblingAlias, async () => {
        assert.throws(() => execFileSync(process.execPath, [siblingEntry], { stdio: "pipe" }),
          /does not provide an export named 'missing'/);
        if (compiler) {
          const build = ["build", siblingEntry, "--test262-host", "-O0", "-o", join(work, "sibling")];
          assert.throws(() => execFileSync(compiler, build, { stdio: "pipe" }), /ResolutionError: SyntaxError:/);
        }
      });
    });
  } finally {
    rmSync(work, { recursive: true, force: true });
  }
});

test("publishes the async completion callback for script and module harnesses", () => {
  const harness = new Map([
    ["assert.js", ""],
    ["sta.js", ""],
    ["doneprintHandle.js", 'function $DONE() { print("Test262:AsyncTestComplete"); }'],
    ["asyncHelpers.js", `function asyncTest() {
      if (!Object.prototype.hasOwnProperty.call(globalThis, "$DONE") || globalThis.$DONE !== $DONE)
        throw new Error("missing async completion callback");
      Promise.resolve().then($DONE);
    }`],
  ]);
  for (const goal of ["commonjs", "module"]) {
    const source = "/*---\nflags: [async]\nincludes: [asyncHelpers.js]\n---*/\nasyncTest();";
    const program = programFor(source, parseMeta(source), true, name => harness.get(name)!);
    const output = execFileSync(process.execPath, [`--input-type=${goal}`, "-e", program], { encoding: "utf8" });
    assert.equal(output, "Test262:AsyncTestComplete\n");
  }
});

test("negative results require a matching type and phase", () => {
  const negative = (phase: string) => parseMeta(`/*---\nnegative:\n  phase: ${phase}\n  type: SyntaxError\n---*/`);
  const generic = outcome(1, { stderr: "test.mjs:2:3: SyntaxError: invalid syntax\n" });
  const uncaught = outcome(1, { stderr: "Uncaught SyntaxError: invalid syntax\n" });
  const resolution = outcome(1, { stderr: "ResolutionError: SyntaxError: missing export\n" });
  assert.equal(compileResult(generic, negative("resolution"))?.category, "fail");
  assert.equal(compileResult(resolution, negative("runtime"))?.category, "fail");
  assert.equal(compileResult(resolution, negative("resolution"))?.category, "pass");
  assert.equal(compileResult(outcome(0), negative("resolution"))?.category, "fail");
  assert.equal(compileResult(outcome(0), negative("runtime")), undefined);
  assert.equal(runtimeResult(uncaught, negative("runtime")).category, "pass");
  assert.equal(runtimeResult(generic, negative("runtime")).category, "fail");
  assert.equal(runtimeResult(outcome(0, { stderr: uncaught.stderr.toString() }), negative("runtime")).category, "fail");
});

test("async completion requires a successful exit and the harness marker", () => {
  const meta = parseMeta("/*---\nflags: [async]\n---*/");
  const success = "Test262:AsyncTestComplete\n";
  assert.equal(runtimeResult(outcome(0), meta).category, "timeout");
  assert.equal(runtimeResult(outcome(0, { stdout: success }), meta).category, "pass");
  assert.equal(runtimeResult(outcome(0, { stdout: success + "Test262:AsyncTestFailure:Error: oops\n" }), meta).category, "fail");
  assert.equal(runtimeResult(outcome(1, { stdout: success }), meta).category, "fail");
  assert.equal(runtimeResult(outcome(null), meta).category, "crash");
  assert.equal(compileResult(outcome(null, { timedOut: true }), meta)?.category, "timeout");
});

test("runtime negatives recognize uncaught Test262Error objects", () => {
  const meta = parseMeta("/*---\nnegative:\n  phase: runtime\n  type: Test262Error\n---*/");
  const stderr = "Uncaught Test262Error { message: '' }\n";
  assert.equal(runtimeResult(outcome(1, { stderr }), meta).category, "pass");
  assert.equal(runtimeResult(outcome(0, { stderr }), meta).category, "fail");
  assert.equal(runtimeResult(outcome(1, { stderr: "Uncaught TypeError: bad value\n" }), meta).category, "fail");
  assert.equal(runtimeResult(outcome(1, { stderr: `other output\n${stderr}` }), meta).category, "fail");
});

test("reports count unsupported diagnostics by variant and directory", () => {
  const meta = parseMeta("");
  const stderr = "source.js:2:5: error[TSL1002]: not supported yet: object literals\n";
  const result = compileResult(outcome(1, { stderr }), meta)!;
  assert.deepEqual(result, { category: "compile-unsupported", detail: "object literals" });
  assert.equal(compileResult(outcome(null, { stderr }), meta)?.category, "crash");
  const report = summarize([
    { id: "language/foo.js:sloppy", ...result, compileMs: 12, opt: "-O0" },
    { id: "language/foo.js:strict", ...result },
    { id: "built-ins/bar.js:sloppy", category: "pass" },
    { id: "built-ins/bar.js:strict", category: "fail", phase: "runtime", detail: "Uncaught TypeError: bad value" },
    { id: "language/baz.js:strict", category: "crash", phase: "compile" },
  ], [], "rev", "Shard 1/1");
  assert.equal(report.byDirectory.language!["compile-unsupported"], 2);
  assert.equal(report.totals.pass, 1);
  assert.deepEqual(report.unsupportedConstructs, [{
    construct: "object literals",
    count: 2,
    variants: ["language/foo.js:sloppy", "language/foo.js:strict"],
  }]);
  assert.deepEqual(report.issues, [
    { id: "built-ins/bar.js:strict", category: "fail", phase: "runtime", detail: "Uncaught TypeError: bad value" },
    { id: "language/baz.js:strict", category: "crash", phase: "compile", detail: undefined },
  ]);
  assert.deepEqual(report.compileTimings, [{ id: "language/foo.js:sloppy", compileMs: 12, opt: "-O0" }]);
});


test("phase records leave compile classifications and diagnostics intact", () => {
  const stderr = "Error: failed to lower\n";
  const original = outcome(1, { stderr });
  const timed = outcome(1, { stderr: 'tsllvm-time-ns: {"frontend":100,"llvm_opt":500}\n' + stderr });
  assert.deepEqual(takeCompileTimings(timed), { frontend: 100, llvm_opt: 500 });
  assert.deepEqual(timed, original);
  const meta = parseMeta("");
  assert.deepEqual(compileResult(timed, meta), compileResult(original, meta));
});
