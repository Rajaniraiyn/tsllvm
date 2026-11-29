import { expect, test } from "bun:test";
import { parseMeta } from "./test262-meta.ts";

test("frontmatter", () => {
  const m = parseMeta(
    "/*---\nesid: x\ndescription: >\n  a: b\nflags: [onlyStrict, async]\nincludes:\n  - a.js\nnegative:\n  phase: parse\n  type: SyntaxError\n---*/\n",
  );
  expect([...m.flags].sort()).toEqual(["async", "onlyStrict"]);
  expect(m.negativePhase).toBe("parse");
  expect(parseMeta("var x;").flags.size).toBe(0);
  expect(parseMeta("/*---\nnegative:\n  phase: runtime\n---*/").negativePhase).toBe("runtime");
  expect([...parseMeta("/*---\nflags:\n  - module\n---*/").flags]).toEqual(["module"]);
});
