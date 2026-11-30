import { execFileSync } from "node:child_process";
import { readFileSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import { ROOT } from "./lib.ts";
import { inShard } from "./test262-suite.ts";

const test262Baseline = "conformance/test262-exec.txt";
const partitions = 32;
const branch = "infra/test262-baseline";
const base = "main";

interface PassReport {
  passes: string[];
  regressions: string[];
  totals: { pass: number };
}

interface Test262Report extends PassReport {
  revision: string;
  scope: string;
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
  return execFileSync(exe, args, { cwd: ROOT, encoding: "utf8", stdio: ["ignore", "pipe", "inherit"] }).trim();
}

const git = (...args: string[]) => command("git", ...args);
const gh = (...args: string[]) => command("gh", ...args);

function remoteHead(ref: string) {
  return git("ls-remote", "--refs", "origin", ref).split("\t")[0]!;
}

function main(directory: string) {
  const { GITHUB_REPOSITORY: repository, GITHUB_SERVER_URL: server, GITHUB_RUN_ID: run } = process.env;
  if (!directory || !repository || !server || !run) throw new Error("Expected a CI run and a report directory");

  const tested = git("rev-parse", "HEAD");
  if (tested !== remoteHead(`refs/heads/${base}`)) {
    console.log(`${base} advanced during the run. The next full run will check its new head.`);
    return;
  }
  const path = join(ROOT, test262Baseline);
  const revision = readFileSync(join(ROOT, "conformance/test262.revision"), "utf8").trim();
  const passes = test262Passes(directory, revision);
  const update = baselineUpdate(readFileSync(path, "utf8"), passes, (id) => id.split("/").slice(0, -1).join("/"));
  if (!update) {
    console.log("No new Test262 passes");
    return;
  }
  writeFileSync(path, update.contents);
  git("add", "--", test262Baseline);

  const ref = `refs/heads/${branch}`;
  const oldHead = remoteHead(ref);
  const tree = git("write-tree");
  if (oldHead) git("fetch", "--no-tags", "--depth=2", "origin", ref);
  const sameProposal = oldHead && git("rev-list", "--parents", "-1", oldHead) === `${oldHead} ${tested}` &&
    git("rev-parse", `${oldHead}^{tree}`) === tree;
  const title = "Refresh conformance baselines";
  if (tested !== remoteHead(`refs/heads/${base}`)) {
    console.log(`${base} advanced while preparing the baseline update.`);
    return;
  }
  if (!sameProposal) {
    const head = git("-c", "user.name=github-actions[bot]",
      "-c", "user.email=41898282+github-actions[bot]@users.noreply.github.com",
      "commit-tree", tree, "-p", tested, "-m", title);
    git("push", `--force-with-lease=${ref}:${oldHead}`, "origin", `${head}:${ref}`);
  }

  const body = [
    "### Test262 execution",
    "",
    update.summary,
    "",
    `Measured at -O2 with every partition passing its baseline check. [Full run](${server}/${repository}/actions/runs/${run}).`,
  ].join("\n");
  const pulls = `repos/${repository}/pulls`;
  const owner = repository.split("/")[0];
  const existing = gh("api", "-X", "GET", pulls, "-f", `base=${base}`,
    "-f", `head=${owner}:${branch}`, "--jq", ".[0].number // empty");
  const fields = ["-f", `title=${title}`, "-f", `body=${body}`, "--jq", ".html_url"];
  console.log(existing
    ? gh("api", "-X", "PATCH", `${pulls}/${existing}`, ...fields)
    : gh("api", "-X", "POST", pulls, "-f", `head=${branch}`, "-f", `base=${base}`, ...fields));
  gh("workflow", "run", "ci.yml", "--repo", repository, "--ref", branch);
}

if (import.meta.main) main(process.argv[2]!);
