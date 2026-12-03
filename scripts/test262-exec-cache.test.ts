import assert from "node:assert/strict";
import { mkdirSync, mkdtempSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { test } from "node:test";
import { compileCacheAnchor } from "./test262-exec-cache.ts";

test("a Test262 cache key follows changes to ICU provider objects and archives", async (t) => {
  const directory = mkdtempSync(join(tmpdir(), "tsllvm-test262-cache-"));
  t.after(() => rmSync(directory, { recursive: true, force: true }));
  const compiler = join(directory, "tsllvm");
  const provider = join(directory, "intl-provider");
  const archive = join(provider, "lib/libtsllvmicu.a");
  const object = join(provider, "lib/number/all/icudt78.o");
  const key = async (env = {}) => (await compileCacheAnchor(compiler, "pin", "precompiled", env)).digest("hex");
  writeFileSync(compiler, "compiler");
  const missing = await key();

  mkdirSync(dirname(object), { recursive: true });
  writeFileSync(archive, "archive one");
  writeFileSync(object, "object one");
  const staged = await key();
  assert.notEqual(staged, missing);
  assert.equal(await key(), staged);

  writeFileSync(object, "object two");
  const updated = await key();
  assert.notEqual(updated, staged);
  writeFileSync(archive, "archive two");
  assert.notEqual(await key(), updated);

  const override = { TSLLVM_INTL_PROVIDER: join(directory, "custom-provider") };
  const customData = join(override.TSLLVM_INTL_PROVIDER, "lib/locale/icudt78.o");
  mkdirSync(dirname(customData), { recursive: true });
  writeFileSync(customData, "custom one");
  const explicit = await key(override);
  writeFileSync(object, "object one");
  assert.equal(await key(override), explicit);
  writeFileSync(customData, "custom two");
  assert.notEqual(await key(override), explicit);
});

test("a Test262 cache key follows the selected RegExp archive", async (t) => {
  const directory = mkdtempSync(join(tmpdir(), "tsllvm-test262-cache-"));
  t.after(() => rmSync(directory, { recursive: true, force: true }));
  const compiler = join(directory, "bin/tsllvm");
  const archive = join(directory, "libtsllvm_regexp.a");
  const sibling = join(dirname(compiler), "libtsllvm_regexp.a");
  const key = async (env = {}) => (await compileCacheAnchor(compiler, "pin", "precompiled", env)).digest("hex");
  mkdirSync(dirname(compiler));
  writeFileSync(compiler, "compiler");
  writeFileSync(archive, "parent one");
  const parent = await key();
  assert.equal(await key(), parent);
  writeFileSync(archive, "parent two");
  assert.notEqual(await key(), parent);

  writeFileSync(sibling, "sibling");
  const selected = await key();
  writeFileSync(archive, "parent one");
  assert.equal(await key(), selected);

  const override = { TSLLVM_REGEXP_ARCHIVE: archive };
  const explicit = await key(override);
  writeFileSync(sibling, "sibling two");
  assert.equal(await key(override), explicit);
  writeFileSync(archive, "parent two");
  assert.notEqual(await key(override), explicit);
});
