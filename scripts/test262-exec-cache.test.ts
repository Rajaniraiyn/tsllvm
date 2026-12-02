import assert from "node:assert/strict";
import { mkdirSync, mkdtempSync, rmSync, symlinkSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { test } from "node:test";
import { compileCacheAnchor } from "./test262-exec-cache.ts";

test("a staged provider or changed link input invalidates Test262 executables", async (t) => {
  const directory = mkdtempSync(join(tmpdir(), "test262-cache-"));
  const keys = ["TSLLVM_INTL_PROVIDER", "TSLLVM_REGEXP_ARCHIVE", "TSLLVM_CC", "TSLLVM_HINTS"];
  const saved = keys.map((key) => process.env[key]);
  t.after(() => {
    rmSync(directory, { recursive: true, force: true });
    keys.forEach((key, i) => {
      if (saved[i] === undefined) delete process.env[key];
      else process.env[key] = saved[i];
    });
  });
  for (const key of keys) delete process.env[key];

  const compiler = join(directory, "tsllvm");
  writeFileSync(compiler, "compiler");
  process.env.TSLLVM_CC = compiler;
  const digest = async () => (await compileCacheAnchor(compiler, "pin", "bitcode")).digest("hex");
  const missing = await digest();

  const provider = join(directory, "provider");
  const lib = join(provider, "lib");
  mkdirSync(lib, { recursive: true });
  symlinkSync(provider, join(directory, "intl-provider"), "dir");
  const data = join(lib, "libtsllvmicu.a");
  writeFileSync(data, "icu one");
  const staged = await digest();
  assert.notEqual(staged, missing);
  assert.equal(await digest(), staged);
  writeFileSync(data, "icu two");
  const updated = await digest();
  assert.notEqual(updated, staged);

  const archive = join(directory, "libtsllvm_regexp.a");
  writeFileSync(archive, "regexp");
  const withRegexp = await digest();
  assert.notEqual(withRegexp, updated);
  process.env.TSLLVM_HINTS = "ast";
  assert.notEqual(await digest(), withRegexp);
});
