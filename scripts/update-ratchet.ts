import { execFileSync } from "node:child_process";
import { readFileSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import { programs } from "./corpus-manifest.ts";
import { ROOT } from "./lib.ts";
import { inShard } from "./test262-suite.ts";

const partitions = 32;
const branch = "infra/test262-baseline";
const base = "main";
const ratchetInputs = [
  "scripts/update-ratchet.ts",
  "scripts/lib.ts",
  "mise.toml",
  "mise.lock",
  ".github/workflows/test262-exec.yml",
  ":(exclude,glob)scripts/*.test.ts",
];

interface PassReport {
  passes: string[];
  regressions: string[];
  totals: { pass: number };
}

interface Test262Report extends PassReport {
  revision: string;
  scope: string;
}

interface CorpusReport extends PassReport {
  total: number;
  oracleIssues: string[];
}

function passingIds(passes: Set<string>, report: PassReport, label: string, validId: (id: string) => boolean) {
  if (!Array.isArray(report.regressions) || report.regressions.length ||
      !Array.isArray(report.passes) || report.passes.length !== report.totals?.pass)
    throw new Error(`${label}: invalid or regressed report`);
  for (const id of report.passes) {
    if (typeof id !== "string" || !validId(id) || passes.has(id))
      throw new Error(`${label}: invalid or duplicate passing ID ${JSON.stringify(id)}`);
    passes.add(id);
  }
}

export function test262Passes(directory: string, revision: string): Set<string> {
  const passes = new Set<string>();
  for (let index = 1; index <= partitions; index++) {
    const folder = join(directory, `test262-exec-full-${index}`);
    const reportName = `test262-exec-1of1-part${index}of${partitions}.json`;
    const path = join(folder, reportName);
    const report: Test262Report = JSON.parse(readFileSync(path, "utf8"));
    if (report.revision !== revision || report.scope !== `Shard 1/1 · Partition ${index}/${partitions} · -O2`)
      throw new Error(`${path}: expected a full partition at -O2 for revision ${revision}`);
    passingIds(passes, report, path, (id) =>
      !/[\r\n]/.test(id) && /^[^#\s].*\.js:(sloppy|strict|module)$/.test(id) &&
      inShard(`partition:${id}`, index, partitions));
  }
  return passes;
}

const corpusGroups = new Map(programs.map(({ id, group }) => [id, group]));

export function corpusPasses(report: CorpusReport) {
  if (report.total !== corpusGroups.size || !Array.isArray(report.oracleIssues) || report.oracleIssues.length)
    throw new Error("Corpus report is incomplete or has Node oracle failures");
  const passes = new Set<string>();
  passingIds(passes, report, "Corpus report", (id) => corpusGroups.has(id));
  return passes;
}

export function baselineUpdate(baseline: string, passes: Set<string>, group: (id: string) => string) {
  const lines = baseline.split(/\r?\n/);
  const previous = new Set(lines.filter((line) => line && !line.startsWith("#")));
  const removed = [...previous].filter((id) => !passes.has(id));
  if (removed.length) throw new Error(`Missing previously passing IDs: ${removed.slice(0, 10).join(", ")}`);

  const gained = [...passes].filter((id) => !previous.has(id));
  if (!gained.length) return;
  const groups = [...Map.groupBy(gained, group)].sort(([a, idsA], [b, idsB]) =>
    idsB.length - idsA.length || a.localeCompare(b, "en"));
  return {
    contents: [...lines.filter((line) => line.startsWith("#")), ...[...passes].sort(), ""].join("\n"),
    summary: `${previous.size} → ${passes.size} passing (+${gained.length})\n\n` +
      groups.slice(0, 10).map(([name, ids]) => `- ${name} (+${ids.length})`).join("\n"),
  };
}

function command(exe: string, ...args: string[]) {
  return execFileSync(exe, args, {
    cwd: ROOT, encoding: "utf8", stdio: ["ignore", "pipe", "inherit"], maxBuffer: 16 * 1024 * 1024,
    env: { ...process.env, NO_COLOR: "1", FORCE_COLOR: undefined, CLICOLOR_FORCE: undefined, GH_FORCE_TTY: undefined },
  }).trim();
}

const git = (...args: string[]) => command("git", ...args);
const gh = (...args: string[]) => command("gh", ...args);

function remoteHead(ref: string) {
  return git("ls-remote", "--refs", "origin", ref).split("\t")[0]!;
}

function main(directory: string, suites: string[]) {
  const { GITHUB_REPOSITORY: repository, GITHUB_SERVER_URL: server, GITHUB_RUN_ID: run } = process.env;
  if (!directory || !repository || !server || !run) throw new Error("Expected a CI run and a report directory");

  const baselines = new Map([
    ["test262", {
      name: "Test262 execution",
      path: "conformance/test262-exec.txt",
      inputs: ["conformance/test262.revision", ":(glob)scripts/test262*.ts", ".github/workflows/run-test262-exec.yml"],
      passes: () => test262Passes(directory, readFileSync(join(ROOT, "conformance/test262.revision"), "utf8").trim()),
      group: (id: string) => id.split("/").slice(0, -1).join("/"),
    }],
    ["corpus", {
      name: "Real-world corpus",
      path: "conformance/corpus.txt",
      inputs: ["conformance/corpus/", ":(glob)scripts/corpus*.ts"],
      passes: () => corpusPasses(JSON.parse(readFileSync(join(directory, "corpus", "corpus.json"), "utf8"))),
      group: (id: string) => corpusGroups.get(id)!,
    }],
  ]);
  if (!suites.length || suites.some((suite) => !baselines.has(suite)))
    throw new Error("Expected one or more successful suites (test262, corpus)");

  const tested = git("rev-parse", "HEAD");
  git("fetch", "--no-tags", "origin", `refs/heads/${base}`);
  const latest = git("rev-parse", "FETCH_HEAD");
  if (git("merge-base", tested, latest) !== tested) {
    console.log(`Tested commit ${tested} is no longer on ${base}.`);
    return;
  }
  const updates = [...new Set(suites)].flatMap((suite) => {
    const { name, path, inputs, passes, group } = baselines.get(suite)!;
    const changedInputs = git("diff", "--name-only", tested, latest, "--", path, ...inputs, ...ratchetInputs);
    if (changedInputs) {
      console.log(`${name}: ratchet inputs changed on ${base}. The next full run will use them.\n${changedInputs}`);
      return [];
    }
    const update = baselineUpdate(git("show", `${tested}:${path}`), passes(), group);
    return update ? [{ name, path, ...update }] : [];
  });
  if (!updates.length) {
    console.log("No eligible baseline gains");
    return;
  }

  for (const { path, contents } of updates) writeFileSync(join(ROOT, path), contents);
  git("add", "--", ...updates.map(({ path }) => path));

  const ref = `refs/heads/${branch}`;
  const oldHead = remoteHead(ref);
  const tree = git("write-tree");
  if (oldHead) git("fetch", "--no-tags", "origin", ref);
  const sameProposal = oldHead && git("rev-list", "--parents", "-1", oldHead) === `${oldHead} ${tested}` &&
    git("rev-parse", `${oldHead}^{tree}`) === tree;
  const title = "Refresh conformance baselines";
  if (!sameProposal) {
    const head = git("-c", "user.name=github-actions[bot]",
      "-c", "user.email=41898282+github-actions[bot]@users.noreply.github.com",
      "commit-tree", tree, "-p", tested, "-m", title);
    git("push", `--force-with-lease=${ref}:${oldHead}`, "origin", `${head}:${ref}`);
  }

  const body = [
    `[Full conformance workflow](${server}/${repository}/actions/runs/${run}) on \`${tested}\`.`,
    "",
    ...updates.flatMap(({ name, summary }) => [`### ${name}`, "", summary, ""]),
    "Design check: records measured gains under the conformance strategy in `research/00-synthesis.md`.",
  ].join("\n");
  const pulls = `repos/${repository}/pulls`;
  const owner = repository.split("/")[0];
  const existing = gh("api", "-X", "GET", pulls, "-f", `base=${base}`,
    "-f", `head=${owner}:${branch}`, "--jq", ".[0].number // empty");
  const fields = ["-f", `title=${title}`, "-f", `body=${body}`, "--jq", ".html_url"];
  console.log(existing
    ? gh("api", "-X", "PATCH", `${pulls}/${existing}`, ...fields)
    : gh("api", "-X", "POST", pulls, "-f", `head=${branch}`, "-f", `base=${base}`, ...fields));
  const dispatch = gh("workflow", "run", "ci.yml", "--repo", repository, "--ref", branch);
  if (dispatch) console.log(dispatch);
}

if (import.meta.main) main(process.argv[2]!, process.argv.slice(3));
