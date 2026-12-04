// Select PR checks and publish the plan for GitHub Actions.
import { execFileSync } from "node:child_process";
import { appendFileSync, readFileSync } from "node:fs";
import { basename, dirname } from "node:path";
import { e2eFixtures } from "./e2e-fixtures.ts";
import { filecheckRuns } from "./filecheck-fixtures.ts";

const fixturePrefix = e2eFixtures + "/";

// `frontend` and `workflows` run on every PR event without waiting for this plan.
const checks = [
  "test262-parse", "native-tests", "filecheck", "difftest",
  "compatibility", "test262-exec", "bench",
] as const;
type Check = typeof checks[number] | "compiler" | "test262-regexp" | "test262-atomics" | "intl-provider" | "intl-runtime" | "test262-intl" | "runtime-rss" | "runtime-asan" | "bench-lto" | "runtime-fd";

const heapRssPath = /^(?:runtime\/|tests\/e2e\/heap\/|tests\/filecheck\/Conversion\/.*heap|scripts\/gc-check\.ts$|crates\/tsllvm-backend\/(?:cpp\/.*(?:Heap|Safepoint)|tests\/mlir\/Conversion\/.*heap))/;
const runtimeAsanPath = /^(?:runtime\/|crates\/tsllvm\/src\/driver\/(?:link|runtime)\.rs$)/;
const runtimeFdPath = /^(?:runtime\/|scripts\/fd-check\.ts$|tests\/e2e\/heap\/_fd-count\/)/;

const regexpPath = /^(?:runtime\/(?:regexp\/|abi\/tsllvm_regexp)|tests\/e2e\/regexp\/|tests\/filecheck\/.*regexp|crates\/tsllvm(?:-frontend\/src\/codegen|\/src\/driver)\/regexp[./]|crates\/tsllvm-regexp\/|crates\/tsllvm-backend\/.*regexp)/i;
const atomicsPath = /^(?:runtime\/(?:binary|async)\/tsllvm_atomics.*\.c|tests\/e2e\/arrays\/atomics-.*\.js|(?:tests\/filecheck|crates\/tsllvm-backend\/tests\/mlir)\/Conversion\/atomics-.*\.mlir)$/;
const test262InputPath = /^(?:scripts\/test262|conformance\/test262(?:-exec\.txt|-parse\.txt|\.revision)$|\.github\/workflows\/(?:run-)?test262-exec\.yml$)/;

// The project survey runs in its own workflow (project-survey.yml), not in PR CI.
const surveyPath = /^(?:scripts\/project-survey[.-]|conformance\/project-survey\/|\.github\/workflows\/project-survey\.yml$)/;

const intlProviderPath = /^(?:runtime\/(?:(?:icu|intl)\/|abi\/tsllvm_intl_)|tests\/intl\/|scripts\/intl-|\.github\/workflows\/build-intl-provider\.yml|mise\.toml$|mise\.lock$)/;

const intlRuntimePath = /^(?:tests\/e2e\/intl\/with-provider\/|tests\/filecheck\/intl-|crates\/tsllvm(?:-frontend\/src\/codegen|\/src\/driver)\/intl(?:\/[a-z_]+)?\.rs|crates\/tsllvm-backend\/(?:cpp\/.*(?:Intl|Locale)\w*\.(?:td|inc|h)|tests\/mlir\/intl-)|scripts\/difftest\.ts)/;

type Pull = { number: number; head: { ref: string }; base: { sha: string }; labels: { name: string }[] };

export function filecheckUsesFixture(fixture: string, runs: string[]) {
  // Keep fixture package siblings together, including inputs imported by the entry.
  return runs.some((run) => {
    const paths = [...run.matchAll(/(?:%e2e\/|tests\/e2e\/)([\w./-]+(?=[\s"'`|;)]|$))/g)];
    const mentions = run.match(/%e2e|tests\/e2e/g)?.length ?? 0;
    return paths.length !== mentions || paths.some(([, path]) => {
      const directory = dirname(path);
      const packageEntry = /^main\.[cm]?[jt]s$/.test(basename(path));
      return path === fixture || path.includes("..") ||
        fixture.startsWith(path.replace(/\/$/, "") + "/") ||
        ((directory.includes("/") || packageEntry) && fixture.startsWith(directory + "/"));
    });
  });
}

function difftestShards(fullMatrix: boolean) {
  const halves = ["1/2", "2/2"] as const;
  // Interleave the halves so every fixture still runs at both optimization
  // levels and in both encodings across the ordinary PR matrix.
  return ["nanbox", "jsc"].flatMap((encoding, encodingIndex) =>
    [0, 2].flatMap((opt, optIndex) => {
      const shards = fullMatrix ? halves : [halves[(encodingIndex + optIndex) % 2]!];
      return shards.map((shard) => ({ encoding, opt, shard, llvmFacts: !fullMatrix || shard === "1/2" }));
    }));
}

export function planCI({
  paths, labels = [], dispatch = false, full = false, fuzzSweep = false, filecheckRuns = [],
}: {
  paths?: string[];
  labels?: string[];
  dispatch?: boolean;
  full?: boolean;
  fuzzSweep?: boolean;
  filecheckRuns?: string[];
}) {
  if (dispatch && fuzzSweep) {
    return {
      jobs: ["compiler", "intl-provider", "compatibility"], reason: "manual differential fuzz sweep",
      difftestMatrix: [], test262Sample: "1/16", test262Partitions: [],
    };
  }
  const selected = new Set<Check | "heap-census">();
  const has = (name: string) => labels.includes("ci:" + name);
  const forced = full || has("full");
  const fullMatrix = forced || paths === undefined;
  let reason = "changed paths";
  if (fullMatrix) {
    checks.forEach((job) => selected.add(job));
    reason = forced ? "full CI" : "change detection unavailable";
  } else {
    for (const path of paths) {
      if (/^(?:(?:docs|research)\/.*|README|conformance\/README)\.md$/.test(path)) continue;
      if (/^scripts\/test262-exec(?:[.-]|$)/.test(path) || path === "conformance/test262-exec.txt") {
        selected.add("test262-exec");
      } else if (path === "scripts/test262.ts" || path === "conformance/test262-parse.txt") {
        selected.add("test262-parse");
      } else if (path.startsWith("scripts/test262") || path === "conformance/test262.revision") {
        selected.add("test262-parse");
        selected.add("test262-exec");
      } else if (path === "conformance/corpus.txt") {
        selected.add("compatibility");
      } else if (path.startsWith(fixturePrefix)) {
        selected.add("difftest");
        if (filecheckUsesFixture(path.slice(fixturePrefix.length), filecheckRuns)) selected.add("filecheck");
        if (/^tests\/e2e\/(?:console\/(?:console_hello|console_native|realm-console-link)|objects\/private-field-link)\.js$/.test(path)) {
          selected.add("compatibility");
        }
      } else if (/^(?:tests\/filecheck|crates\/tsllvm-backend\/tests\/mlir)\//.test(path)) {
        selected.add("filecheck");
      } else if (path.startsWith("bench/") || path === "scripts/bench.ts" || path === "scripts/typed-bench.ts") {
        selected.add("bench");
      } else if (/^scripts\/bench-gate(?:\.test)?\.ts$/.test(path)) {
        // The gate statistics are unit-tested in the frontend job.
        selected.add("frontend");
        selected.add("bench");
      } else if (surveyPath.test(path)) {
        continue;
      } else {
        checks.forEach((job) => selected.add(job));
        reason = "paths select all general checks";
        break;
      }
    }
  }

  if (forced || paths === undefined || paths.some((path) => runtimeAsanPath.test(path))) {
    selected.add("runtime-asan");
  }
  if (forced || paths === undefined || paths.some((path) => intlProviderPath.test(path))) {
    selected.add("intl-provider");
  }
  if (selected.has("intl-provider") || paths?.some((path) => intlRuntimePath.test(path))) {
    selected.add("intl-provider");
    selected.add("intl-runtime");
    selected.add("test262-intl");
  }
  if (paths?.some((path) => regexpPath.test(path))) selected.add("test262-regexp");
  if (paths?.some((path) => atomicsPath.test(path))) selected.add("test262-atomics");
  if (forced || paths === undefined || paths.some((path) => heapRssPath.test(path))) {
    selected.add("runtime-rss");
  }
  if (forced || paths === undefined || paths.some((path) => runtimeFdPath.test(path))) {
    selected.add("runtime-fd");
  }
  if (has("bench")) {
    selected.add("bench");
    if (paths?.includes("scripts/bench-lto.ts")) selected.add("bench-lto");
    if (paths?.some((path) => /(?:heap_census|gc-census|heap-escaping-control)\./.test(path))) {
      selected.add("heap-census");
      selected.add("intl-provider");
    }
  }
  if (has("test262-wide")) selected.add("test262-exec");
  if (!forced && has("skip-test262")) {
    selected.delete("test262-parse");
    selected.delete("test262-exec");
    selected.delete("test262-regexp");
    selected.delete("test262-atomics");
    selected.delete("test262-intl");
  }
  if (selected.has("test262-exec") || selected.has("test262-regexp") ||
      selected.has("test262-atomics") || selected.has("difftest") ||
      selected.has("compatibility") || selected.has("runtime-asan")) {
    selected.add("intl-provider");
  }
  const compilerChecks = ["test262-parse", "filecheck", "difftest", "compatibility", "test262-exec", "test262-regexp", "test262-atomics", "test262-intl", "bench", "intl-runtime", "runtime-asan", "runtime-rss", "runtime-fd"] as const;
  if (compilerChecks.some((job) => selected.has(job))) selected.add("compiler");
  const difftestMatrix = selected.has("difftest") ? difftestShards(fullMatrix) : [];
  const wide = has("test262-wide") && selected.has("test262-exec");
  const standardSample = fullMatrix || paths?.some((path) => test262InputPath.test(path));
  const test262Sample = wide ? "1/8" : standardSample ? "1/16" : "1/32";
  const partitionCount = test262Sample === "1/32" ? 4 : 8;
  const test262Partitions = Array.from({ length: partitionCount }, (_, index) => `${index + 1}/${partitionCount}`);
  return { jobs: [...selected], reason, difftestMatrix, test262Sample, test262Partitions };
}

function command(program: string, ...args: string[]) {
  return execFileSync(program, args, { encoding: "utf8", maxBuffer: 16 * 1024 * 1024 });
}

/** GitHub's own diff of a PR against its base, so each stacked PR covers only its layer. */
export function changedPaths(pull: number, repository: string, run = command) {
  return run("gh", "pr", "diff", String(pull), "--name-only", "--repo", repository).split("\n").filter(Boolean);
}

export function mainFailure(pull: Pick<Pull, "head" | "labels">, repository: string, run = command) {
  if (pull.head.ref.startsWith("infra/main-fix") || pull.labels.some(({ name }) => name === "main-fix")) return;
  try {
    const { workflow_runs } = JSON.parse(run("gh", "api",
      `repos/${repository}/actions/workflows/ci.yml/runs?branch=main&event=push&status=completed&per_page=100`)) as {
      workflow_runs: { conclusion: string; head_sha: string }[];
    };
    const latest = workflow_runs.find(({ conclusion }) => conclusion !== "cancelled");
    if (latest?.conclusion === "failure") return latest.head_sha;
  } catch {
    console.warn("Unable to check main CI; continuing with normal CI selection");
  }
}

function main() {
  const { GITHUB_EVENT_NAME, GITHUB_EVENT_PATH, GITHUB_REF, GITHUB_REF_NAME, GITHUB_REPOSITORY, GITHUB_OUTPUT, FUZZ_SWEEP } =
    process.env;
  const dispatch = GITHUB_EVENT_NAME === "workflow_dispatch";
  const fuzzSweep = dispatch && FUZZ_SWEEP === "true";
  const full = GITHUB_EVENT_NAME === "push" || (dispatch && GITHUB_REF === "refs/heads/main");
  let paths: string[] | undefined;
  let base = "";
  let fixtureRuns: string[] = [];
  let pull: Pull | undefined;
  if (!full && !fuzzSweep) {
    pull = JSON.parse(readFileSync(GITHUB_EVENT_PATH!, "utf8")).pull_request;
    if (GITHUB_EVENT_NAME === "pull_request" && pull) {
      const failedMain = mainFailure(pull, GITHUB_REPOSITORY!);
      if (failedMain) {
        console.log(`::error::main is red at ${failedMain}; rerun after main is green, or add the main-fix label`);
        process.exitCode = 1;
        return;
      }
    }
    try {
      if (dispatch) {
        // The ratchet bot dispatches CI for its own PR branch.
        const view = JSON.parse(command("gh", "pr", "view", GITHUB_REF_NAME!, "--repo", GITHUB_REPOSITORY!,
          "--json", "number,headRefName,baseRefOid,labels")) as
          { number: number; headRefName: string; baseRefOid: string; labels: { name: string }[] };
        pull = { number: view.number, head: { ref: view.headRefName }, base: { sha: view.baseRefOid }, labels: view.labels };
      }
      if (pull) {
        base = pull.base.sha;
        paths = changedPaths(pull.number, GITHUB_REPOSITORY!);
        if (paths.some((path) => path.startsWith(fixturePrefix))) {
          fixtureRuns = filecheckRuns().map(({ cmd }) => cmd);
        }
      }
    } catch (error) {
      console.warn("Unable to determine changed paths; using full path selection", error);
      paths = undefined;
    }
  }

  const { jobs, reason, difftestMatrix, test262Sample, test262Partitions } = planCI({
    paths, labels: pull?.labels.map(({ name }) => name), dispatch, full, fuzzSweep, filecheckRuns: fixtureRuns,
  });
  const weakCollections = jobs.includes("test262-exec") && paths?.some((path) =>
    /^runtime\/tsllvm_(?:heap_|weak_|finalization_|collections\.)/.test(path));
  console.log(reason, jobs);
  if (process.env.GITHUB_STEP_SUMMARY) appendFileSync(process.env.GITHUB_STEP_SUMMARY, `${reason}: ${jobs.join(", ") || "no jobs"}\n`);
  appendFileSync(GITHUB_OUTPUT!, [
    `jobs=${JSON.stringify(jobs)}`, `base=${base}`, `weak-collections=${Boolean(weakCollections)}`,
    `difftest-matrix=${JSON.stringify(difftestMatrix)}`, `test262-sample=${test262Sample}`,
    `test262-partitions=${JSON.stringify(test262Partitions)}`, "",
  ].join("\n"));
}

if (import.meta.main) main();
