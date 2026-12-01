// Run the real-world compatibility corpus against Node and the native compiler.
import { mkdir, mkdtemp, readFile, rename, rm, stat, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";
import { parseArgs } from "node:util";
import { fetchSource } from "./corpus-fetch.ts";
import { type Program, type SourceId, programs, sources } from "./corpus-manifest.ts";
import { describeStreamDifferences } from "./differential.ts";
import { CPUS, type Outcome, ROOT, pool, run } from "./lib.ts";

const categories = ["pass", "fail", "compile-unsupported", "crash", "timeout"] as const;
type Category = typeof categories[number];
type Phase = "node" | "compile" | "native";
interface Verdict {
  category: Category;
  phase?: Phase;
  detail?: string;
  construct?: string;
}

export function classify(outcome: Outcome, phase: Phase): Verdict | undefined {
  if (outcome.timedOut) return { category: "timeout", phase };
  if (outcome.code === null) return { category: "crash", phase };
  if (outcome.truncated) return { category: "fail", phase, detail: "output exceeded the limit" };
  if (phase === "native" || outcome.code === 0) return;
  const stderr = outcome.stderr.toString().trim();
  if (phase === "compile" && outcome.code === 101 && /^thread .* panicked at /m.test(stderr))
    return { category: "crash", phase, detail: stderr };
  const construct = phase === "compile" && outcome.code === 1
    ? /^.*:\d+:\d+: (?:error\[TSL1002\]: )?not supported yet: (.+)$/m.exec(stderr)?.[1]
    : undefined;
  if (construct) return { category: "compile-unsupported", phase, construct };
  return { category: "fail", phase, detail: stderr || `exit ${outcome.code}` };
}

export function compare(want: Outcome, got: Outcome): Verdict {
  const details = describeStreamDifferences(want, got);
  if (want.code !== got.code) details.unshift(`exit status: Node ${want.code}, native ${got.code}`);
  return details.length
    ? { category: "fail", phase: "native", detail: details.join("\n") }
    : { category: "pass" };
}

type NativeResult = Verdict & {
  binaryBytes?: number;
  compileMs?: number;
  runMs?: number;
  outputs?: { node: ReturnType<typeof display>; native: ReturnType<typeof display> };
};
type HintMode = "off" | "ast" | "on";
type HintResult = NativeResult & { mode: HintMode };
type CaseResult = NativeResult & Pick<Program, "id" | "group" | "source" | "hints"> & {
  hintComparisons?: HintResult[];
};
function display(outcome: Outcome) {
  return { code: outcome.code, stdout: outcome.stdout.toString(), stderr: outcome.stderr.toString() };
}

export async function stage(c: Program, cwd: string, upstream: Map<string, Buffer>): Promise<void> {
  const sourceRoot = c.package ? join(cwd, "node_modules", c.package) : cwd;
  for (const [path, contents] of upstream) {
    const dest = join(sourceRoot, path);
    await mkdir(dirname(dest), { recursive: true });
    await writeFile(dest, contents);
  }
  if (c.package || !upstream.has(c.entry)) {
    const contents = await readFile(join(ROOT, "conformance/corpus", c.entry));
    const parts = (c.scripts ?? []).flatMap((path) => {
      const bytes = upstream.get(path);
      if (!bytes) throw new Error(`missing pinned script ${path} for ${c.id}`);
      return [bytes, Buffer.from("\n;\n")];
    });
    await writeFile(join(cwd, c.entry), Buffer.concat([...parts, contents]));
  }
}

async function execute(c: Program, cwd: string, compiler: string): Promise<CaseResult> {
  const identity = { id: c.id, group: c.group, source: c.source, hints: c.hints };
  const options = {
    cwd,
    env: { ...process.env, TZ: "UTC", LC_ALL: "C", NODE_OPTIONS: undefined, NODE_PATH: undefined, FORCE_COLOR: undefined },
    maxOutputBytes: 64 * 1024,
    killGroup: true,
    timeoutMs: 5_000,
  };
  const entry = join(cwd, c.entry);
  const args = c.args ?? [];
  const want = await run([process.execPath, entry, ...args], options);
  const oracleIssue = classify(want, "node");
  if (oracleIssue) return { ...identity, ...oracleIssue };
  async function native(mode?: HintMode): Promise<NativeResult> {
    const executable = join(cwd, `.tsllvm-program${mode ? `-${mode}` : ""}`);
    const compileStart = performance.now();
    const built = await run([compiler, "build", entry, "-o", executable], {
      ...options,
      env: { ...options.env, TSLLVM_HINTS: mode ?? options.env.TSLLVM_HINTS },
      // Concurrent whole-runtime optimization needs headroom on CI runners.
      timeoutMs: 30_000,
    });
    const compileMs = performance.now() - compileStart;
    const compileIssue = classify(built, "compile");
    if (compileIssue) return { ...compileIssue, compileMs };
    const runStart = performance.now();
    const got = await run([executable, ...args], options);
    const runMs = performance.now() - runStart;
    const verdict = classify(got, "native") ?? compare(want, got);
    return {
      ...verdict,
      compileMs,
      runMs,
      binaryBytes: (await stat(executable)).size,
      outputs: verdict.category === "fail" ? { node: display(want), native: display(got) } : undefined,
    };
  }

  if (!c.hints) return { ...identity, ...await native() };
  const hintComparisons: HintResult[] = [];
  for (const mode of ["off", "ast", c.hints] as const) {
    hintComparisons.push({ mode, ...await native(mode) });
  }
  const failure = hintComparisons.find(({ category }) => category !== "pass");
  const selected = failure ?? hintComparisons.at(-1)!;
  const { mode, ...result } = selected;
  if (failure) {
    const reason = result.detail ?? result.construct;
    result.detail = reason ? `hints=${mode}: ${reason}` : `hints=${mode}`;
  }
  return { ...identity, ...result, hintComparisons };
}

function totals(results: CaseResult[]) {
  const counts = Object.fromEntries(categories.map((category) => [category, 0])) as Record<Category, number>;
  for (const { category } of results) counts[category]++;
  return counts;
}

export function summarize(results: CaseResult[], baseline: Set<string>) {
  const passes = results.filter(({ category }) => category === "pass").map(({ id }) => id).sort();
  const regressions = [...baseline].filter((id) => !passes.includes(id)).sort();
  const oracleIssues = results.filter(({ phase }) => phase === "node").map(({ id }) => id);
  const byGroup = Object.fromEntries([...Map.groupBy(results, ({ group }) => group)].map(
    ([group, cases]) => [group, totals(cases)],
  ));
  const unsupported = Map.groupBy(results.filter(({ construct }) => construct !== undefined), ({ construct }) => construct!);
  const unsupportedConstructs = [...unsupported].map(([construct, cases]) => ({
    construct,
    programs: cases.map(({ id }) => id).sort(),
    count: cases.length,
  })).sort((a, b) => b.count - a.count || a.construct.localeCompare(b.construct, "en"));
  return { total: results.length, totals: totals(results), byGroup, unsupportedConstructs, regressions, oracleIssues, passes, results };
}

function markdown(report: ReturnType<typeof summarize>, elapsed: string) {
  const row = (label: string, counts: ReturnType<typeof totals>) =>
    `| ${label} | ${categories.map((category) => counts[category]).join(" | ")} |`;
  const hinted = report.results.filter(({ hintComparisons }) => hintComparisons?.length);
  const ms = (value?: number) => value?.toFixed(2) ?? "";
  const cell = (value: string) => value.replaceAll("|", "\\|").replaceAll("\n", " ");
  return [
    "# Real-world compatibility corpus",
    "",
    `Node ${process.version}. ${report.total} programs in ${elapsed}s, ${report.regressions.length} baseline regressions.`,
    "",
    `| Group | ${categories.join(" | ")} |`,
    `| --- | ${categories.map(() => "---:").join(" | ")} |`,
    row("**Total**", report.totals),
    ...Object.entries(report.byGroup).map(([group, counts]) => row(group, counts)),
    "",
    "## First unsupported construct by program",
    "",
    "| Construct | Count | Programs |",
    "| --- | ---: | --- |",
    ...report.unsupportedConstructs.map(({ construct, count, programs }) =>
      `| ${cell(construct)} | ${count} | ${programs.join(", ")} |`),
    "",
    "## Program results",
    "",
    "| Program | Result | Phase | Detail |",
    "| --- | --- | --- | --- |",
    ...report.results.map(({ id, category, phase, detail, construct }) =>
      `| ${id} | ${category} | ${phase ?? ""} | ${cell((detail ?? construct ?? "").slice(0, 300))} |`),
    "",
    ...(hinted.length ? [
      "## TypeScript hint modes",
      "",
      "Each mode is checked against Node. Timings are single measurements including startup.",
      "",
      "| Program | Hints | Result | Compile (ms) | Run (ms) | Executable bytes |",
      "| --- | --- | --- | ---: | ---: | ---: |",
      ...hinted.flatMap(({ id, hintComparisons }) => hintComparisons!.map(
        ({ mode, category, compileMs, runMs, binaryBytes }) =>
          `| ${id} | ${mode} | ${category} | ${ms(compileMs)} | ${ms(runMs)} | ${binaryBytes ?? ""} |`,
      )),
      "",
    ] : []),
  ].join("\n");
}

async function main(): Promise<void> {
  const { values } = parseArgs({
    options: {
      tsllvm: { type: "string", default: join(ROOT, "target/ci/tsllvm") },
      case: { type: "string", multiple: true },
      "update-baseline": { type: "boolean" },
    },
  });
  const selected = new Set(values.case);
  const focused = selected.size > 0;
  const cases = focused ? programs.filter(({ id }) => selected.has(id)) : programs;
  if (cases.length !== selected.size && focused) {
    const unknown = [...selected].filter((id) => !cases.some((c) => c.id === id));
    throw new Error(`Unknown corpus case: ${unknown.join(", ")}`);
  }
  if (focused && values["update-baseline"]) {
    throw new Error("--update-baseline requires the full corpus");
  }
  const compiler = resolve(values.tsllvm!);
  const baselinePath = join(ROOT, "conformance/corpus.txt");
  const baseline = new Set((await readFile(baselinePath, "utf8")).split(/\r?\n/)
    .filter((line) => line && !line.startsWith("#") && (!focused || selected.has(line))));
  const start = performance.now();
  const sourceIds = new Set<SourceId>(cases.flatMap(({ source }) => source ? [source] : []));
  const vendor = new Map(await pool([...sourceIds], 2, async (source) =>
    [source, await fetchSource(source)] as const));
  const work = await mkdtemp(join(tmpdir(), "tsllvm-corpus-"));
  let results: CaseResult[];
  try {
    results = await pool(cases, Math.min(CPUS, 4), async (c) => {
      const cwd = join(work, c.id);
      await mkdir(cwd);
      await stage(c, cwd, c.source ? vendor.get(c.source)! : new Map());
      return execute(c, cwd, compiler);
    });
  } finally {
    await rm(work, { recursive: true, force: true });
  }

  const report = summarize(results, baseline);
  const elapsed = ((performance.now() - start) / 1000).toFixed(1);
  const summary = markdown(report, elapsed);
  if (focused) {
    console.log(summary);
    if (report.passes.length !== report.total) process.exitCode = 1;
    return;
  }
  const out = join(ROOT, "out");
  await mkdir(out, { recursive: true });
  await Promise.all([
    writeFile(join(out, "corpus.json"), JSON.stringify({ node: process.version, seconds: Number(elapsed), sources, ...report }, null, 2) + "\n"),
    writeFile(join(out, "corpus.md"), summary),
  ]);
  console.log(summary);
  for (const id of report.regressions) console.error(`REGRESSION: ${id}`);
  for (const id of report.oracleIssues) console.error(`ORACLE FAILED: ${id}`);
  if (report.regressions.length || report.oracleIssues.length) {
    process.exitCode = 1;
  } else if (values["update-baseline"]) {
    const temp = `${baselinePath}.${process.pid}.tmp`;
    await writeFile(temp, "# Passing real-world corpus program IDs\n" + report.passes.map((id) => id + "\n").join(""));
    await rename(temp, baselinePath);
  }
}

if (import.meta.main) await main();
