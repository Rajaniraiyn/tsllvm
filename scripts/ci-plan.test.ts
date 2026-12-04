import assert from "node:assert/strict";
import { test } from "node:test";
import { changedPaths, mainFailure, planCI } from "./ci-plan.ts";

const mainGuardPull = {
  head: { ref: "topic" },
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
  assert.deepEqual(jobs(["docs/building.md", "research/design/unified-core.md", "conformance/README.md"]), []);
  assert.deepEqual(jobs(["scripts/test262-exec-case.ts"]), ["test262-exec", "intl-provider", "compiler"]);
  assert.deepEqual(jobs(["scripts/test262.ts"]), ["test262-parse", "compiler"]);
  assert.deepEqual(jobs(["conformance/corpus.txt"]), ["compatibility", "intl-provider", "compiler"]);
  assert.deepEqual(jobs(["conformance/test262-exec.txt", "conformance/corpus.txt"]),
    ["test262-exec", "compatibility", "intl-provider", "compiler"]);
  assert.deepEqual(jobs(["bench/new.js"]), ["bench", "compiler"]);
  assert.deepEqual(jobs(["scripts/typed-bench.ts"]), ["bench", "compiler"]);
  assert.deepEqual(jobs(["scripts/bench-gate.ts", "scripts/bench-gate.test.ts"]), ["frontend", "bench", "compiler"]);
  assert.deepEqual(jobs(["scripts/project-survey.ts", "conformance/project-survey/lock.json",
    ".github/workflows/project-survey.yml"]), ["frontend", "workflows"]);
  const runs = ["%tsllvm build %e2e/modules/example/main.mjs | FileCheck %s"];
  assert.deepEqual(jobs(["tests/e2e/modules/standalone.mjs"], runs), ["difftest", "intl-provider", "compiler"]);
  assert.deepEqual(jobs(["tests/e2e/modules/example/dep.mjs"], runs), ["difftest", "filecheck", "intl-provider", "compiler"]);
  assert.deepEqual(jobs(["tests/e2e/objects/private-field-link.js"]),
    ["difftest", "compatibility", "intl-provider", "compiler"]);
  assert.deepEqual(jobs(["tests/e2e/pkg/dep.mjs"], ["%tsllvm build %e2e/pkg/main.mjs"]),
    ["difftest", "filecheck", "intl-provider", "compiler"]);
  const nodeRuns = ["%tsllvm build %e2e/node/fs/promises/main.mjs | FileCheck %s"];
  assert.deepEqual(jobs(["tests/e2e/node/fs/promises/dep.mjs"], nodeRuns),
    ["difftest", "filecheck", "intl-provider", "compiler"]);
  assert.deepEqual(jobs(["tests/e2e/node/fs/sync/main.mjs"], nodeRuns),
    ["difftest", "intl-provider", "compiler"]);
  const all = planCI({ full: true }).jobs.filter((job) =>
    job !== "intl-runtime" && job !== "test262-intl" && job !== "runtime-rss" && job !== "runtime-asan" && job !== "runtime-fd");
  assert.deepEqual(jobs(["runtime/core.c"]).filter((job) => job !== "runtime-rss" && job !== "runtime-asan" && job !== "runtime-fd"), all);
  assert.deepEqual(jobs(["new-tool.cfg"]), all);
  assert.deepEqual(jobs([".github/workflows/ci.yml"]), all);
});

test("runs the sanitized e2e suite for runtime changes and main", () => {
  for (const path of ["runtime/heap/tsllvm_heap.c", "runtime/tsllvm_rt.c", "crates/tsllvm/src/driver/runtime.rs", "crates/tsllvm/src/driver/link.rs"]) {
    const { jobs } = planCI({ paths: [path], labels: ["ci:skip-test262"] });
    assert.ok(jobs.includes("runtime-asan"), path);
    assert.ok(jobs.includes("compiler"), path);
    assert.ok(jobs.includes("intl-provider"), path);
  }
  assert.ok(planCI({ full: true }).jobs.includes("runtime-asan"));
  assert.ok(!planCI({ paths: ["crates/tsllvm-frontend/src/lib.rs"] }).jobs.includes("runtime-asan"));
});

test("plans from GitHub's diff of the PR against its own base", () => {
  const run = (program: string, ...args: string[]) => {
    assert.deepEqual([program, ...args], ["gh", "pr", "diff", "7", "--name-only", "--repo", repository]);
    return "tests/e2e/sample.js\nconformance/corpus.txt\n";
  };
  assert.deepEqual(changedPaths(7, repository, run), ["tests/e2e/sample.js", "conformance/corpus.txt"]);
});

test("limits FileCheck-only changes and preserves focused and full coverage", () => {
  for (const path of ["tests/filecheck/console.mlir", "crates/tsllvm-backend/tests/mlir/Conversion/console.mlir"]) {
    const paths = [path];
    assert.deepEqual(planCI({ paths }).jobs, ["filecheck", "compiler"]);
    assert.deepEqual(planCI({ paths, full: true }).jobs, planCI({ full: true }).jobs);
    assert.deepEqual(planCI({ paths, labels: ["ci:full"] }).jobs, planCI({ full: true }).jobs);
  }
  assert.deepEqual(planCI({ paths: ["crates/tsllvm-backend/tests/mlir/Conversion/regexp.mlir"] }).jobs,
    ["filecheck", "test262-regexp", "intl-provider", "compiler"]);
  assert.deepEqual(planCI({ paths: ["crates/tsllvm-backend/tests/mlir/Conversion/native-heap-roots.mlir"] }).jobs,
    ["filecheck", "runtime-rss", "compiler"]);
});

test("a fuzz sweep dispatch selects only compatibility and its inputs", () => {
  assert.deepEqual(planCI({ dispatch: true, full: true, fuzzSweep: true }).jobs,
    ["compiler", "intl-provider", "compatibility"]);
  assert.deepEqual(planCI({ paths: ["README.md"], fuzzSweep: true }).jobs, []);
});

test("runs the descriptor probe for changes to the runtime or probe and on main", () => {
  for (const path of ["runtime/tsllvm_node_fs_async_files.c", "scripts/fd-check.ts", "tests/e2e/heap/_fd-count/main.mjs"]) {
    const { jobs } = planCI({ paths: [path] });
    assert.ok(jobs.includes("runtime-fd"), path);
    assert.ok(jobs.includes("compiler"), path);
  }
  assert.ok(planCI({ full: true }).jobs.includes("runtime-fd"));
  assert.ok(!planCI({ paths: ["scripts/bench.ts"] }).jobs.includes("runtime-fd"));
});

test("applies explicit coverage overrides", () => {
  const paths = ["tests/e2e/sample.js"];
  const wide = planCI({ paths: ["README.md"], labels: ["ci:test262-wide"] });
  assert.deepEqual(wide.jobs, ["test262-exec", "intl-provider", "compiler"]);
  assert.equal(wide.test262Sample, "1/8");
  assert.equal(wide.test262Partitions.length, 8);
  assert.deepEqual(planCI({ paths, labels: ["ci:test262-wide", "ci:skip-test262", "ci:bench"] }).jobs,
    ["difftest", "bench", "intl-provider", "compiler"]);
  assert.deepEqual(planCI({ paths, labels: ["ci:full", "ci:skip-test262"] }).jobs,
    planCI({ full: true }).jobs);
});

test("runs each difftest fixture in both encodings and at both optimization levels on PRs", () => {
  const { difftestMatrix } = planCI({ paths: ["tests/e2e/sample.js"] });
  assert.equal(difftestMatrix.length, 4);
  for (const shard of ["1/2", "2/2"]) {
    const jobs = difftestMatrix.filter((job) => job.shard === shard);
    assert.deepEqual(jobs.map((job) => job.encoding).sort(), ["jsc", "nanbox"]);
    assert.deepEqual(jobs.map((job) => job.opt).sort(), [0, 2]);
  }
  assert.ok(difftestMatrix.every((job) => job.llvmFacts));
});

test("keeps full matrices on main, full overrides, and missing paths", () => {
  const paths = ["crates/tsllvm/src/main.rs"];
  for (const plan of [planCI({ paths, full: true }), planCI({ paths, labels: ["ci:full"] }), planCI({})]) {
    assert.equal(plan.difftestMatrix.length, 8);
    for (const encoding of ["nanbox", "jsc"]) {
      for (const opt of [0, 2]) {
        const jobs = plan.difftestMatrix.filter((job) => job.encoding === encoding && job.opt === opt);
        assert.deepEqual(jobs.map((job) => [job.shard, job.llvmFacts]), [["1/2", true], ["2/2", false]]);
      }
    }
    assert.equal(plan.test262Sample, "1/16");
    assert.deepEqual(plan.test262Partitions, ["1/8", "2/8", "3/8", "4/8", "5/8", "6/8", "7/8", "8/8"]);
  }
});

test("uses four Test262 partitions for ordinary PRs and eight for Test262 inputs", () => {
  const ordinary = planCI({ paths: ["crates/tsllvm/src/main.rs"] });
  assert.equal(ordinary.test262Sample, "1/32");
  assert.deepEqual(ordinary.test262Partitions, ["1/4", "2/4", "3/4", "4/4"]);
  for (const path of ["scripts/test262-exec.ts", "conformance/test262-exec.txt", ".github/workflows/run-test262-exec.yml"]) {
    const plan = planCI({ paths: [path] });
    assert.equal(plan.test262Sample, "1/16");
    assert.equal(plan.test262Partitions.length, 8);
  }
});

test("reports heap census in the benchmark job for a labelled census change", () => {
  const paths = ["scripts/gc-census.ts"];
  assert.ok(planCI({ paths, labels: ["ci:bench"] }).jobs.includes("heap-census"));
  const workload = planCI({ paths: ["bench/heap-escaping-control.js"], labels: ["ci:bench"] }).jobs;
  assert.ok(workload.includes("intl-provider"));
  assert.ok(!planCI({ paths }).jobs.includes("heap-census"));
  assert.ok(!planCI({ paths: ["bench/int32-loop.js"], labels: ["ci:bench"] }).jobs.includes("heap-census"));
});

test("selects focused RegExp execution only for relevant changes", () => {
  for (const path of [
    "crates/tsllvm-frontend/src/codegen/regexp/mlir.rs",
    "crates/tsllvm-regexp/src/compile.rs",
    "crates/tsllvm-backend/cpp/RegExpJit.cpp",
    "runtime/regexp/tsllvm_regexp_dynamic.c",
    "runtime/regexp/tsllvm_regexp_native.c",
    "runtime/abi/tsllvm_regexp_helpers.def",
    "tests/e2e/regexp/regexp-computed.js",
    "tests/filecheck/Conversion/regexp.mlir",
  ]) {
    const paths = [path];
    const { jobs } = planCI({ paths });
    assert.ok(jobs.includes("test262-regexp"), path);
    assert.ok(jobs.includes("compiler"), path);
    assert.ok(jobs.includes("intl-provider"), path);
    assert.ok(!planCI({ paths, labels: ["ci:skip-test262"] }).jobs.includes("test262-regexp"), path);
  }
  assert.deepEqual(planCI({ paths: ["research/design/regexp.md"] }).jobs, []);
});

test("selects the Atomics execution shard for Atomics changes", () => {
  for (const path of [
    "runtime/binary/tsllvm_atomics.c",
    "runtime/async/tsllvm_atomics_async.c",
    "tests/e2e/arrays/atomics-wait.js",
    "tests/filecheck/Conversion/atomics-access.mlir",
  ]) {
    const paths = [path];
    const { jobs } = planCI({ paths });
    assert.ok(jobs.includes("test262-atomics"), path);
    assert.ok(jobs.includes("compiler"), path);
    assert.ok(jobs.includes("intl-provider"), path);
    assert.ok(!planCI({ paths, labels: ["ci:skip-test262"] }).jobs.includes("test262-atomics"), path);
  }
  assert.deepEqual(planCI({ paths: ["docs/product.md"] }).jobs, []);
});

test("runs the RSS bound on main and changes affecting heap workloads", () => {
  for (const path of [
    "runtime/heap/tsllvm_heap.c", "scripts/gc-check.ts",
    "tests/e2e/heap/collection-storage.js", "tests/filecheck/Conversion/heap-static-roots.mlir",
    "crates/tsllvm-backend/cpp/ProgramHeapRoots.inc",
  ]) {
    const { jobs } = planCI({ paths: [path] });
    assert.ok(jobs.includes("runtime-rss"), path);
    assert.ok(jobs.includes("compiler"), path);
  }
  assert.ok(planCI({ full: true }).jobs.includes("runtime-rss"));
  assert.ok(!planCI({ paths: ["scripts/bench.ts"] }).jobs.includes("runtime-rss"));
});


test("selects the static Intl provider for relevant stack changes", () => {
  for (const path of [
    "runtime/icu/tsllvm_icu_number.c", "runtime/icu/tsllvm_intl_lookup.c", "runtime/abi/tsllvm_intl_units.def",
    "runtime/intl/tsllvm_intl_locales.c", "scripts/intl-service-data.ts", "tests/intl/provider.c", "mise.lock",
    "crates/tsllvm-frontend/src/codegen/intl.rs", "crates/tsllvm-frontend/src/codegen/intl/number.rs",
    "crates/tsllvm-backend/cpp/lib/Conversion/IntlDateLowering.inc",
    "crates/tsllvm-backend/cpp/include/tsllvm/Dialect/Dyn/DynIntlNumberOps.td",
    "crates/tsllvm-backend/cpp/lib/Conversion/DateLocaleReachability.inc",
    "tests/filecheck/intl-number-objects.mlir",
  ]) {
    assert.ok(planCI({ paths: [path] }).jobs.includes("intl-provider"), path);
    assert.ok(planCI({ paths: [path] }).jobs.includes("intl-runtime"), path);
    assert.ok(planCI({ paths: [path] }).jobs.includes("test262-intl"), path);
    assert.ok(!planCI({ paths: [path], labels: ["ci:skip-test262"] }).jobs.includes("test262-intl"), path);
  }
  assert.ok(planCI({ full: true }).jobs.includes("intl-provider"));
  assert.deepEqual(planCI({ paths: ["research/design/intl.md"] }).jobs, []);
  assert.ok(!planCI({ paths: ["crates/tsllvm-frontend/src/codegen/graph/commonjs.rs"] }).jobs.includes("intl-runtime"));
});
