import assert from "node:assert/strict";
import { test } from "node:test";
import { parseMeta } from "./test262-meta.ts";

test("frontmatter", () => {
  const m = parseMeta(
    "/*---\nesid: x\ndescription: >\n  a: b\nflags: [onlyStrict, async]\nincludes:\n  - a.js\nnegative:\n  phase: parse\n  type: SyntaxError\n---*/\n",
  );
  assert.deepEqual([...m.flags].sort(), ["async", "onlyStrict"]);
  assert.equal(m.negativePhase, "parse");
  assert.equal(parseMeta("var x;").flags.size, 0);
  assert.equal(parseMeta("/*---\nnegative:\n  phase: runtime\n---*/").negativePhase, "runtime");
  assert.deepEqual([...parseMeta("/*---\nflags:\n  - module\n---*/").flags], ["module"]);
});
