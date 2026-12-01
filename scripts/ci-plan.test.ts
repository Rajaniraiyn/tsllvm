import assert from "node:assert/strict";
import { test } from "node:test";
import { changedPaths, mainFailure, planCI, stackPosition } from "./ci-plan.ts";

const mainGuardPull = {
  head: { ref: "topic", sha: "topic", repo: null },
  labels: [],
};
const repository = "owner/tsllvm";

test("guards PR CI on the newest completed non-cancelled main push run", () => {
  const failure = { conclusion: "failure", head_sha: "failed-sha" };
  const success = { conclusion: "success", head_sha: "green-sha" };
  const cancelled = { conclusion: "cancelled", head_sha: "cancelled-sha" };
  const lookup = (...workflow_runs: object[]) => (program: string, ...args: string[]) => {
    assert.equal(program, "gh");
    assert.deepEqual(args, ["api",
      `repos/${repository}/actions/workflows/ci.yml/runs?branch=main&event=push&status=completed&per_page=100`]);
    return JSON.stringify({ workflow_runs });
  };
  assert.equal(mainFailure(mainGuardPull, repository, lookup(cancelled, failure, success)), failure.head_sha);
  assert.equal(mainFailure(mainGuardPull, repository, lookup(cancelled, success, failure)), undefined);
  assert.equal(mainFailure(mainGuardPull, repository, lookup(cancelled)), undefined);
});

test("allows main fixes and fails open when the Actions API errors", () => {
  let requests = 0;
  const unavailable = () => {
    requests++;
    throw new Error("API unavailable");
  };
  assert.equal(mainFailure({ ...mainGuardPull, labels: [{ name: "main-fix" }] }, repository, unavailable), undefined);
  const head = { ...mainGuardPull.head, ref: "infra/main-fix-ci" };
  assert.equal(mainFailure({ ...mainGuardPull, head }, repository, unavailable), undefined);
  assert.equal(requests, 0);
  assert.equal(mainFailure(mainGuardPull, repository, unavailable), undefined);
  assert.equal(requests, 1);
});

test("selects checks by changed path and FileCheck fixture dependency", () => {
  const jobs = (paths: string[], filecheckRuns?: string[]) => planCI({ paths, filecheckRuns }).jobs;
  assert.deepEqual(jobs(["docs/building.md", "research/design/unified-core.md"]), []);
  assert.deepEqual(jobs(["scripts/test262-exec-case.ts"]), ["test262-exec", "intl-provider", "compiler"]);
  assert.deepEqual(jobs(["scripts/test262.ts"]), ["test262-parse"]);
  assert.deepEqual(jobs(["conformance/corpus.txt"]), ["compatibility", "intl-provider", "compiler"]);
  assert.deepEqual(jobs(["conformance/test262-exec.txt", "conformance/corpus.txt"]),
    ["test262-exec", "compatibility", "intl-provider", "compiler"]);
  assert.deepEqual(jobs(["bench/new.js"]), ["bench", "compiler"]);
  const runs = ["%tsllvm build %e2e/modules/example/main.mjs | FileCheck %s"];
  assert.deepEqual(jobs(["tests/e2e/modules/standalone.mjs"], runs), ["difftest", "intl-provider", "compiler"]);
  assert.deepEqual(jobs(["tests/e2e/modules/example/dep.mjs"], runs), ["difftest", "filecheck", "intl-provider", "compiler"]);
  assert.deepEqual(jobs(["tests/e2e/objects/private-field-link.js"]),
    ["difftest", "compatibility", "intl-provider", "compiler"]);
  assert.deepEqual(jobs(["tests/e2e/pkg/dep.mjs"], ["%tsllvm build %e2e/pkg/main.mjs"]),
    ["difftest", "filecheck", "intl-provider", "compiler"]);
  const all = planCI({ full: true }).jobs.filter((job) =>
    job !== "intl-runtime" && job !== "test262-intl");
  assert.deepEqual(jobs(["runtime/core.c"]), all);
  assert.deepEqual(jobs(["new-tool.cfg"]), all);
  assert.deepEqual(jobs([".github/workflows/ci.yml"]), all);
});

test("a dispatch plans from the shared ancestor of the checked-out head and PR base", () => {
  const mergeBase = "a".repeat(40);
  const base = "b".repeat(40);
  const head = "c".repeat(40);
  const run = (program: string, ...args: string[]) => {
    if (program === "gh") {
      assert.deepEqual(args, ["api", "--method", "GET", `repos/${repository}/compare/${base}...${head}`,
        "-f", "per_page=1", "--jq", ".merge_base_commit.sha"]);
      return mergeBase + "\n";
    }
    switch (args[0]) {
      case "rev-parse": return head + "\n";
      case "fetch": return "";
      case "diff": {
        const start = args[4];
        assert.ok(start === mergeBase || start === base);
        return start === mergeBase ? "conformance/corpus.txt\0" : "runtime/core.c\0conformance/corpus.txt\0";
      }
      default: throw new Error(`Unexpected git command: ${args.join(" ")}`);
    }
  };
  assert.deepEqual(changedPaths(base, repository, run), ["conformance/corpus.txt"]);
  assert.deepEqual(changedPaths(base, undefined, run), ["runtime/core.c", "conformance/corpus.txt"]);
});

test("a fuzz sweep dispatch selects only compatibility and its inputs", () => {
  assert.deepEqual(planCI({ dispatch: true, full: true, fuzzSweep: true }).jobs,
    ["compiler", "intl-provider", "compatibility"]);
  assert.deepEqual(planCI({ paths: ["README.md"], fuzzSweep: true }).jobs, []);
});

test("selects across a stack and applies explicit overrides", () => {
  const ref = (name: string, repo = "owner/tsllvm") => ({ ref: name, sha: name, repo: { full_name: repo } });
  const bottom = { number: 1, head: ref("bottom"), base: ref("main"), labels: [] };
  const top = { number: 2, head: ref("top"), base: ref("bottom"), labels: [] };
  const fork = { number: 3, head: ref("bottom", "fork/tsllvm"), base: ref("main"), labels: [] };
  const open = [fork, bottom, top];
  assert.deepEqual(stackPosition(top, open), { child: undefined, base: "main" });
  assert.deepEqual(stackPosition(bottom, open), { child: 2, base: "main" });
  assert.deepEqual(stackPosition(fork, open), { child: undefined, base: "main" });

  const paths = ["tests/e2e/sample.js"];
  assert.deepEqual(planCI({ paths, child: 2 }).jobs, []);
  assert.deepEqual(planCI({ paths, child: 2, dispatch: true }).jobs, ["difftest", "intl-provider", "compiler"]);
  assert.deepEqual(planCI({ paths, child: 2, labels: ["ci:run"] }).jobs, ["difftest", "intl-provider", "compiler"]);
  const wide = planCI({ paths: ["README.md"], labels: ["ci:test262-wide"] });
  assert.deepEqual(wide.jobs, ["test262-exec", "intl-provider", "compiler"]);
  assert.equal(wide.wide, true);
  assert.deepEqual(planCI({ paths, labels: ["ci:test262-wide", "ci:skip-test262", "ci:bench"] }).jobs,
    ["difftest", "bench", "intl-provider", "compiler"]);
  assert.deepEqual(planCI({ paths, child: 2, labels: ["ci:full", "ci:skip-test262"] }).jobs,
    planCI({ full: true }).jobs);
});

test("selects focused RegExp execution only for relevant changes", () => {
  for (const path of [
    "crates/tsllvm/src/codegen/regexp/mlir.rs",
    "crates/tsllvm-regexp/src/compile.rs",
    "crates/tsllvm-backend/cpp/RegExpJit.cpp",
    "runtime/tsllvm_regexp_dynamic.c",
    "tests/e2e/regexp/regexp-computed.js",
  ]) {
    const paths = [path];
    const { jobs } = planCI({ paths });
    assert.ok(jobs.includes("test262-regexp"), path);
    assert.ok(jobs.includes("compiler"), path);
    assert.ok(jobs.includes("intl-provider"), path);
    assert.ok(!planCI({ paths, labels: ["ci:skip-test262"] }).jobs.includes("test262-regexp"), path);
    assert.deepEqual(planCI({ paths, child: 2 }).jobs, []);
  }
  assert.deepEqual(planCI({ paths: ["research/design/regexp.md"] }).jobs, []);
});

test("selects the Atomics execution shard for Atomics changes", () => {
  const paths = ["tests/e2e/arrays/atomics-wait.js"];
  const { jobs } = planCI({ paths });
  assert.ok(jobs.includes("test262-atomics"));
  assert.ok(jobs.includes("compiler"));
  assert.ok(jobs.includes("intl-provider"));
  assert.ok(!planCI({ paths, labels: ["ci:skip-test262"] }).jobs.includes("test262-atomics"));
  assert.deepEqual(planCI({ paths: ["docs/product.md"] }).jobs, []);
});


test("selects the static Intl provider for relevant stack changes", () => {
  for (const path of [
    "runtime/tsllvm_icu_number.c", "runtime/tsllvm_intl_lookup.c",
    "scripts/intl-service-data.ts", "tests/intl/provider.c", "mise.lock",
    "crates/tsllvm/src/codegen/intl_number.rs",
  ]) {
    assert.ok(planCI({ paths: [path] }).jobs.includes("intl-provider"), path);
    assert.ok(planCI({ paths: [path] }).jobs.includes("intl-runtime"), path);
    assert.ok(planCI({ paths: [path] }).jobs.includes("test262-intl"), path);
    assert.ok(!planCI({ paths: [path], labels: ["ci:skip-test262"] }).jobs.includes("test262-intl"), path);
    assert.deepEqual(planCI({ paths: [path], child: 2 }).jobs, []);
  }
  assert.ok(planCI({ full: true }).jobs.includes("intl-provider"));
  assert.deepEqual(planCI({ paths: ["research/design/intl.md"] }).jobs, []);
});
