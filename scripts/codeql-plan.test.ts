import assert from "node:assert/strict";
import { test } from "node:test";
import { codeqlLanguages, languages } from "./codeql-plan.ts";

test("selects the CodeQL languages whose extractor reads a changed path", () => {
  assert.deepEqual(codeqlLanguages(["docs/building.md", "research/ci-cost.md"]), []);
  assert.deepEqual(codeqlLanguages(["tests/e2e/objects/a.js", "conformance/test262-exec.txt", "bench/x.js",
    "third_party/oxc/src/lib.rs"]), []);
  assert.deepEqual(codeqlLanguages([".github/workflows/ci.yml"]), ["actions", "javascript-typescript"]);
  assert.deepEqual(codeqlLanguages(["runtime/tsllvm_rt.c", "crates/tsllvm-backend/cpp/Dyn.td"]), ["c-cpp"]);
  assert.deepEqual(codeqlLanguages(["scripts/difftest.ts"]), ["javascript-typescript"]);
  assert.deepEqual(codeqlLanguages(["crates/tsllvm/src/main.rs"]), ["rust"]);
  assert.deepEqual(codeqlLanguages(["Cargo.lock"]), ["rust"]);
  assert.deepEqual(codeqlLanguages(["crates/tsllvm-frontend/Cargo.toml"]), ["rust"]);
  assert.deepEqual(codeqlLanguages(["crates/tsllvm/src/driver/link.rs", "runtime/core/tsllvm_rt.h",
    "scripts/ci-plan.ts"]), ["c-cpp", "javascript-typescript", "rust"]);
});

test("analyzes every language for shared inputs or unknown changes", () => {
  assert.deepEqual(codeqlLanguages(undefined), [...languages]);
  assert.deepEqual(codeqlLanguages([".github/codeql/codeql-config.yml"]), [...languages]);
  assert.deepEqual(codeqlLanguages([".github/workflows/codeql.yml"]), [...languages]);
  assert.deepEqual(codeqlLanguages(["scripts/codeql-plan.ts"]), [...languages]);
});
