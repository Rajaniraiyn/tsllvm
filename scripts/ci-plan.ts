// Select PR checks and publish the plan for GitHub Actions.
import { execFileSync } from "node:child_process";
import { appendFileSync, globSync, readFileSync } from "node:fs";
import { basename, dirname } from "node:path";

const checks = [
  "frontend", "test262-parse", "native-tests", "filecheck", "difftest",
  "compatibility", "test262-exec", "workflows", "bench",
] as const;
type Check = typeof checks[number] | "compiler" | "test262-regexp" | "test262-atomics" | "intl-provider" | "intl-runtime" | "test262-intl";

const regexpPath = /^(?:runtime\/tsllvm_regexp|tests\/e2e\/regexp\/|crates\/tsllvm\/src\/(?:codegen|driver)\/regexp[./]|crates\/tsllvm-regexp\/|crates\/tsllvm-backend\/.*regexp)/i;
const atomicsPath = /^(?:runtime\/tsllvm_atomics.*\.c|tests\/e2e\/arrays\/atomics-.*\.js|crates\/tsllvm-backend\/tests\/mlir\/Conversion\/atomics-.*\.mlir)$/;

const intlProviderPath = /^(?:runtime\/tsllvm_(?:icu|intl)_|tests\/intl\/|scripts\/intl-|\.github\/workflows\/build-intl-provider\.yml|mise\.toml$|mise\.lock$)/;

const intlRuntimePath = /^(?:tests\/e2e\/intl\/with-provider\/|crates\/tsllvm\/src\/(?:codegen|driver)\/intl(?:_[a-z]+)*\.rs|crates\/tsllvm-backend\/.*(?:IntlOps\.td|IntlLowering\.inc|IntlReachability\.inc)|runtime\/tsllvm_intl_locales\.c|scripts\/difftest\.ts)/;

type Ref = { ref: string; sha: string; repo: { full_name: string } | null };
type Pull = { number: number; head: Ref; base: Ref; labels: { name: string }[] };

export function stackPosition(pull: Pull, open: Pull[]) {
  function sameBranch(a: Ref, b: Ref) {
    return a.ref === b.ref && a.repo !== null && a.repo.full_name === b.repo?.full_name;
  }
  const child = open.find((candidate) => sameBranch(candidate.base, pull.head));
  let root = pull;
  const seen = new Set([root.number]);
  for (;;) {
    const parent = open.find((candidate) => sameBranch(candidate.head, root.base));
    if (!parent) return { child: child?.number, base: root.base.sha };
    if (seen.has(parent.number)) throw new Error("Cyclic pull request bases");
    seen.add(parent.number);
    root = parent;
  }
}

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

export function planCI({
  paths, labels = [], child, dispatch = false, full = false, fuzzSweep = false, filecheckRuns = [],
}: {
  paths?: string[];
  labels?: string[];
  child?: number;
  dispatch?: boolean;
  full?: boolean;
  fuzzSweep?: boolean;
  filecheckRuns?: string[];
}) {
  if (dispatch && fuzzSweep) {
    return { jobs: ["compiler", "intl-provider", "compatibility"], wide: false, reason: "manual differential fuzz sweep" };
  }
  const selected = new Set<Check>();
  const has = (name: string) => labels.includes("ci:" + name);
  const forced = full || has("full");
  if (child && !dispatch && !["run", "full", "bench", "test262-wide"].some(has)) {
    return { jobs: [], wide: false, reason: `covered by stack child #${child}` };
  }

  let reason = "changed paths";
  if (forced || paths === undefined) {
    checks.forEach((job) => selected.add(job));
    reason = forced ? "full CI" : "change detection unavailable";
  } else {
    for (const path of paths) {
      if (/^(?:(?:docs|research)\/.*|README)\.md$/.test(path)) continue;
      if (/^scripts\/test262-exec(?:[.-]|$)/.test(path) || path === "conformance/test262-exec.txt") {
        selected.add("test262-exec");
      } else if (path === "scripts/test262.ts" || path === "conformance/test262-parse.txt") {
        selected.add("test262-parse");
      } else if (path.startsWith("scripts/test262") || path === "conformance/test262.revision") {
        selected.add("test262-parse");
        selected.add("test262-exec");
      } else if (path === "conformance/corpus.txt") {
        selected.add("compatibility");
      } else if (path.startsWith("tests/e2e/")) {
        selected.add("difftest");
        if (filecheckUsesFixture(path.slice("tests/e2e/".length), filecheckRuns)) selected.add("filecheck");
        if (/^tests\/e2e\/(?:console\/(?:console_hello|console_native|realm-console-link)|objects\/private-field-link)\.js$/.test(path)) {
          selected.add("compatibility");
        }
      } else if (path.startsWith("bench/") || path === "scripts/bench.ts") {
        selected.add("bench");
      } else {
        checks.forEach((job) => selected.add(job));
        reason = "paths require full CI";
        break;
      }
    }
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
  if (has("bench")) selected.add("bench");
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
      selected.has("compatibility")) {
    selected.add("intl-provider");
  }
  const compilerChecks = ["filecheck", "difftest", "compatibility", "test262-exec", "test262-regexp", "test262-atomics", "test262-intl", "bench", "intl-runtime"] as const;
  if (compilerChecks.some((job) => selected.has(job))) selected.add("compiler");
  return { jobs: [...selected], wide: has("test262-wide") && selected.has("test262-exec"), reason };
}

function command(program: string, ...args: string[]) {
  return execFileSync(program, args, { encoding: "utf8", maxBuffer: 16 * 1024 * 1024 });
}

export function changedPaths(base: string, dispatchRepository?: string, run = command) {
  // Dispatch checks the branch head. Use its merge base so newer changes on
  // the base branch do not enter the plan. Baseline checks still use the PR base.
  let start = base;
  if (dispatchRepository) {
    const head = run("git", "rev-parse", "HEAD").trim();
    start = run("gh", "api", "--method", "GET",
      `repos/${dispatchRepository}/compare/${base}...${head}`,
      "-f", "per_page=1", "--jq", ".merge_base_commit.sha").trim();
    if (!/^[0-9a-f]{40}$/.test(start)) throw new Error("Missing dispatch merge base");
  }
  run("git", "fetch", "--quiet", "--no-tags", "--depth=1", "origin", start);
  return run("git", "diff", "--name-only", "--no-renames", "-z", start, "HEAD", "--")
    .split("\0").filter(Boolean);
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

function filecheckCommands() {
  const dir = "crates/tsllvm-backend/tests/mlir";
  return globSync("**/*.mlir", { cwd: dir }).flatMap((file) =>
    readFileSync(`${dir}/${file}`, "utf8").split("\n").flatMap((line) =>
      /^\s*\/\/ RUN:(.*)$/.exec(line)?.[1] ?? []),
  );
}

function main() {
  const { GITHUB_EVENT_NAME, GITHUB_EVENT_PATH, GITHUB_REF, GITHUB_REF_NAME, GITHUB_REPOSITORY, GITHUB_OUTPUT, FUZZ_SWEEP } =
    process.env;
  const dispatch = GITHUB_EVENT_NAME === "workflow_dispatch";
  const fuzzSweep = dispatch && FUZZ_SWEEP === "true";
  const full = GITHUB_EVENT_NAME === "push" || GITHUB_EVENT_NAME === "merge_group" ||
    (dispatch && GITHUB_REF === "refs/heads/main");
  let paths: string[] | undefined;
  let child: number | undefined;
  let base = "";
  let filecheckRuns: string[] = [];
  let pull: Pull | undefined;
  if (!full && !fuzzSweep) {
    pull = JSON.parse(readFileSync(GITHUB_EVENT_PATH!, "utf8")).pull_request;
    if (GITHUB_EVENT_NAME === "pull_request" && pull) {
      const failedMain = mainFailure(pull, GITHUB_REPOSITORY!);
      if (failedMain) {
        appendFileSync(GITHUB_OUTPUT!, `jobs=[]\nmain-red=${failedMain}\n`);
        return;
      }
    }
    base = pull?.base.sha ?? "";
    try {
      const open = (JSON.parse(command("gh", "api", "--paginate", "--slurp",
        `repos/${GITHUB_REPOSITORY}/pulls?state=open&per_page=100`)) as Pull[][]).flat();
      if (dispatch && GITHUB_REF?.startsWith("refs/heads/")) {
        pull = open.find(({ head }) => head.ref === GITHUB_REF_NAME && head.repo?.full_name === GITHUB_REPOSITORY);
      }
      if (pull) {
        base = pull.base.sha;
        ({ child, base } = stackPosition(pull, open));
        paths = changedPaths(base, dispatch ? GITHUB_REPOSITORY : undefined);
        if (paths.some((path) => path.startsWith("tests/e2e/"))) filecheckRuns = filecheckCommands();
      }
    } catch (error) {
      console.warn("Unable to determine changed paths; using full path selection", error);
      child = undefined;
      paths = undefined;
    }
  }

  const { jobs, wide, reason } = planCI({
    paths, labels: pull?.labels.map(({ name }) => name), child, dispatch, full, fuzzSweep, filecheckRuns,
  });
  const weakCollections = jobs.includes("test262-exec") && paths?.some((path) =>
    /^runtime\/tsllvm_(?:heap_|weak_|finalization_|collections\.)/.test(path));
  console.log(reason, jobs);
  appendFileSync(GITHUB_OUTPUT!, `jobs=${JSON.stringify(jobs)}\nwide=${wide}\nreason=${reason}\nbase=${base}\nweak-collections=${Boolean(weakCollections)}\n`);
}

if (import.meta.main) main();
