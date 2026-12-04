// Specialization census (#1054): compile the benchmarks, the real-world corpus
// and the project survey with `--print specialization` and tabulate, per
// runtime entry point, how many program call sites LLVM inlined or deleted,
// left on a cold path, or left general, and what blocked the general ones.
// Compile only; nothing is run. CI-only (.github/workflows/specialization-census.yml).
//
//   node scripts/specialization-census.ts --tsllvm target/ci/tsllvm --set bench --out out/census
//   node scripts/specialization-census.ts --report out/census --out out
import { mkdir, mkdtemp, readdir, readFile, rm, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import { basename, join, resolve } from "node:path";
import { parseArgs } from "node:util";
import { fetchSource } from "./corpus-fetch.ts";
import { programs } from "./corpus-manifest.ts";
import { stage as stageCorpus } from "./corpus.ts";
import { parseShard, ROOT, run } from "./lib.ts";

export interface Entry {
  callee: string;
  sites: number;
  inlined: number;
  removed: number;
  cold: number;
  general: number;
  constantArgs?: number;
  body: boolean;
  size: number;
  memory?: string;
  blockers: Record<string, number>;
}
export interface Census {
  programFunctions: number;
  sites: number;
  inlined: number;
  removed: number;
  cold: number;
  general: number;
  untaggedCalls: number;
  blockers: Record<string, number>;
  entries: Entry[];
  residual: { callee: string; calls: number; memory?: string }[];
  loopClobbers?: { callee: string; calls: number; memory?: string; opaque?: string[] }[];
  remarks: Record<string, { passed: number; missed: number; analysis: number; reasons: Record<string, number> }>;
}
interface Result { set: string; id: string; status: "ok" | "failed"; compileMs: number; error?: string; census?: Census }

export function parseCensus(stderr: string): Census | undefined {
  const line = stderr.split("\n").find((l) => l.startsWith("tsllvm specialization "));
  return line ? JSON.parse(line.slice("tsllvm specialization ".length)) as Census : undefined;
}

type Workload = { set: string; id: string; prepare: (dir: string) => Promise<string> };

async function workloads(set: string, work: string): Promise<Workload[]> {
  const list: Workload[] = [];
  if (set === "bench" || set === "all") {
    for (const dir of ["bench", "bench/typed"]) {
      for (const name of (await readdir(join(ROOT, dir))).sort()) {
        if (!/\.(js|ts)$/.test(name) || name === "mlir-passes.ts") continue;
        list.push({ set: "bench", id: `${dir === "bench" ? "" : "typed/"}${basename(name)}`, prepare: async () => join(ROOT, dir, name) });
      }
    }
  }
  if (set === "corpus" || set === "all") {
    const sources = new Map<string, Promise<Map<string, Buffer>>>();
    for (const program of programs) {
      list.push({
        set: "corpus", id: program.id, prepare: async (dir) => {
          let upstream = new Map<string, Buffer>();
          if (program.source) {
            if (!sources.has(program.source)) sources.set(program.source, fetchSource(program.source));
            upstream = await sources.get(program.source)!;
          }
          await stageCorpus(program, dir, upstream);
          return join(dir, program.entry);
        },
      });
    }
  }
  if (set === "survey" || set === "all") {
    const { projects } = await import("./project-survey-manifest.ts");
    const { stage } = await import("./project-survey.ts");
    for (const project of projects) {
      list.push({
        set: "survey", id: project.id, prepare: async (dir) => {
          const { entry } = await stage(project, dir, work);
          return join(dir, entry);
        },
      });
    }
  }
  return list;
}

async function measure(compiler: string, item: Workload, work: string): Promise<Result> {
  const dir = join(work, item.set, item.id.replace(/[^\w.-]/g, "_"));
  await mkdir(dir, { recursive: true });
  try {
    const entry = await item.prepare(dir);
    const start = performance.now();
    const built = await run([compiler, "build", entry, "-o", join(dir, "census.exe"), "--print", "specialization"], {
      cwd: dir, timeoutMs: 600_000, killGroup: true,
    });
    const compileMs = Math.round(performance.now() - start);
    const stderr = built.stderr.toString();
    const census = parseCensus(stderr);
    if (built.code !== 0 || !census) {
      const error = stderr.split("\n").find((l) => l.includes("error")) ?? stderr.slice(0, 200);
      return { set: item.set, id: item.id, status: "failed", compileMs, error };
    }
    return { set: item.set, id: item.id, status: "ok", compileMs, census };
  } catch (error) {
    return { set: item.set, id: item.id, status: "failed", compileMs: 0, error: String(error).slice(0, 200) };
  } finally {
    await rm(dir, { recursive: true, force: true });
  }
}

const pct = (n: number, d: number) => d ? `${(100 * n / d).toFixed(1)}%` : "–";
function add(into: Record<string, number>, key: string, n: number) { into[key] = (into[key] ?? 0) + n; }
function top(record: Record<string, number>, n: number): [string, number][] {
  return Object.entries(record).sort((a, b) => b[1] - a[1] || a[0].localeCompare(b[0])).slice(0, n);
}

export function report(results: Result[]): string {
  const lines: string[] = [];
  const sets = ["bench", "corpus", "survey"].filter((set) => results.some((r) => r.set === set));
  lines.push("| Set | Compiled | Sites | Inlined | Removed | Cold path | General |", "| --- | ---: | ---: | ---: | ---: | ---: | ---: |");
  const groups = [...sets.map((set) => [set, results.filter((r) => r.set === set)] as const), ["all", results] as const];
  for (const [set, group] of groups) {
    const ok = group.filter((r) => r.census);
    const t = { sites: 0, inlined: 0, removed: 0, cold: 0, general: 0 };
    for (const { census } of ok) for (const k of Object.keys(t) as (keyof typeof t)[]) t[k] += census![k];
    lines.push(`| ${set} | ${ok.length}/${group.length} | ${t.sites} | ${t.inlined} (${pct(t.inlined, t.sites)}) | ${t.removed} (${pct(t.removed, t.sites)}) | ${t.cold} (${pct(t.cold, t.sites)}) | ${t.general} (${pct(t.general, t.sites)}) |`);
  }
  const ok = results.filter((r) => r.census);
  const blockers: Record<string, number> = {};
  const entries = new Map<string, Entry & { programs: number }>();
  const residual: Record<string, number> = {};
  const residualMemory: Record<string, string> = {};
  const remarks: Record<string, { passed: number; missed: number; analysis: number }> = {};
  const reasons: Record<string, Record<string, number>> = {};
  const memoryOfGeneral: Record<string, number> = {};
  const clobbers: Record<string, number> = {};
  const clobberInfo: Record<string, { memory?: string; opaque?: string[] }> = {};
  for (const { census } of ok) {
    for (const [k, v] of Object.entries(census!.blockers)) add(blockers, k, v);
    for (const e of census!.entries) {
      const into = entries.get(e.callee) ?? { ...e, sites: 0, inlined: 0, removed: 0, cold: 0, general: 0, blockers: {}, programs: 0 };
      into.programs++;
      for (const k of ["sites", "inlined", "removed", "cold", "general"] as const) into[k] += e[k];
      into.constantArgs = (into.constantArgs ?? 0) + (e.constantArgs ?? 0);
      for (const [b, n] of Object.entries(e.blockers)) add(into.blockers, b, n);
      if (e.memory) into.memory = e.memory;
      if (e.general) add(memoryOfGeneral, e.memory ?? "(deleted)", e.general);
      entries.set(e.callee, into);
    }
    for (const c of census!.loopClobbers ?? []) {
      add(clobbers, c.callee, c.calls);
      clobberInfo[c.callee] = { memory: c.memory, opaque: c.opaque };
    }
    for (const r of census!.residual) {
      add(residual, r.callee, r.calls);
      if (r.memory) residualMemory[r.callee] = r.memory;
    }
    for (const [pass, r] of Object.entries(census!.remarks)) {
      const into = remarks[pass] ??= { passed: 0, missed: 0, analysis: 0 };
      into.passed += r.passed; into.missed += r.missed; into.analysis += r.analysis;
      for (const [why, n] of Object.entries(r.reasons)) add(reasons[pass] ??= {}, why, n);
    }
  }
  const general = Object.values(blockers).reduce((a, b) => a + b, 0);
  lines.push("", "Blockers of general sites, all sets:", "", "| Blocker | Sites | Share |", "| --- | ---: | ---: |");
  for (const [why, n] of top(blockers, 15)) lines.push(`| ${why} | ${n} | ${pct(n, general)} |`);
  lines.push("", "Memory effects LLVM inferred for the callees of general sites:", "", "| Callee memory | General sites |", "| --- | ---: |");
  for (const [m, n] of top(memoryOfGeneral, 10)) lines.push(`| ${m} | ${n} |`);
  lines.push("", "Runtime entry points by sites, all sets (top 40):", "",
    "| Entry point | Programs | Sites | Inlined | Removed | Cold | General | Size | Memory | Main blocker |",
    "| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- | --- |");
  for (const e of [...entries.values()].sort((a, b) => b.sites - a.sites || a.callee.localeCompare(b.callee)).slice(0, 40)) {
    const [main] = top(e.blockers, 1);
    lines.push(`| \`${e.callee}\` | ${e.programs} | ${e.sites} | ${e.inlined} | ${e.removed} | ${e.cold} | ${e.general} | ${e.body ? e.size : "decl"} | ${e.memory ?? "–"} | ${main ? `${main[0]} (${main[1]})` : "–"} |`);
  }
  const constant = [...entries.values()].filter((e) => e.constantArgs).sort((a, b) => b.constantArgs! - a.constantArgs! || a.callee.localeCompare(b.callee));
  lines.push("", "General sites whose arguments are all constants after optimization: candidates for folding or build-time execution when the entry is idempotent (top 20):", "",
    "| Entry point | Constant-argument general sites | General | Memory |", "| --- | ---: | ---: | --- |");
  for (const e of constant.slice(0, 20)) lines.push(`| \`${e.callee}\` | ${e.constantArgs} | ${e.general} | ${e.memory ?? "–"} |`);
  lines.push("", "Calls that may write memory inside loops of program code, hot paths only (top 20). LICM and GVN must assume each clobbers every load in its loop. \"Opaque\" lists what the callee's body calls that LLVM cannot see through:", "",
    "| Callee | Calls in loops | Memory | Opaque calls in its body |", "| --- | ---: | --- | --- |");
  for (const [callee, n] of top(clobbers, 20)) {
    const info = clobberInfo[callee] ?? {};
    const opaque = info.opaque ?? [];
    lines.push(`| \`${callee}\` | ${n} | ${info.memory ?? "–"} | ${opaque.length ? opaque.slice(0, 6).map((o) => `\`${o}\``).join(", ") + (opaque.length > 6 ? ", …" : "") : "–"} |`);
  }
  lines.push("", "Calls left in program code by inlined runtime bodies, hot paths only (top 20):", "", "| Callee | Calls | Memory |", "| --- | ---: | --- |");
  for (const [callee, n] of top(residual, 20)) lines.push(`| \`${callee}\` | ${n} | ${residualMemory[callee] ?? "–"} |`);
  lines.push("", "Optimization remarks in program functions, all sets:", "", "| Pass | Applied | Missed | Analysis |", "| --- | ---: | ---: | ---: |");
  for (const [pass, r] of Object.entries(remarks).sort((a, b) => (b[1].passed + b[1].missed) - (a[1].passed + a[1].missed))) {
    lines.push(`| ${pass} | ${r.passed} | ${r.missed} | ${r.analysis} |`);
  }
  for (const pass of ["loop-vectorize", "slp-vectorizer", "licm", "gvn", "loop-unroll", "function-specialization", "ipsccp"]) {
    if (!reasons[pass]) continue;
    lines.push("", `Top missed or analysis reasons, ${pass}:`, "", "| Reason | Count |", "| --- | ---: |");
    for (const [why, n] of top(reasons[pass]!, 8)) lines.push(`| ${why.replaceAll("|", "\\|")} | ${n} |`);
  }
  const failed = results.filter((r) => !r.census);
  if (failed.length) {
    lines.push("", `Not compiled (${failed.length}): ${failed.map((r) => `${r.set}/${r.id}`).join(", ")}.`);
  }
  return lines.join("\n");
}

async function main() {
  const { values } = parseArgs({
    options: {
      tsllvm: { type: "string", default: join(ROOT, "target/ci/tsllvm") },
      set: { type: "string", default: "all" },
      shard: { type: "string", default: "1/1" },
      out: { type: "string", default: join(ROOT, "out/specialization-census") },
      report: { type: "string" },
    },
  });
  const out = resolve(values.out!);
  await mkdir(out, { recursive: true });
  if (values.report) {
    const results: Result[] = [];
    for (const name of await readdir(resolve(values.report), { recursive: true })) {
      if (/census-.*\.json$/.test(name)) results.push(...JSON.parse(await readFile(join(resolve(values.report), name), "utf8")) as Result[]);
    }
    const markdown = report(results);
    await writeFile(join(out, "specialization-census.md"), markdown + "\n");
    console.log(markdown);
    return;
  }
  const [index, count] = parseShard(values.shard!, "--shard");
  const work = await mkdtemp(join(tmpdir(), "tsllvm-spec-census-"));
  const all = await workloads(values.set!, work);
  const mine = all.filter((_, i) => i % count === index - 1);
  const results: Result[] = [];
  try {
    for (const item of mine) {
      const result = await measure(resolve(values.tsllvm!), item, work);
      console.log(`${result.set}/${result.id}: ${result.status} ${result.compileMs} ms${result.census ? ` sites=${result.census.sites} general=${result.census.general}` : ` ${result.error ?? ""}`}`);
      results.push(result);
    }
  } finally {
    await rm(work, { recursive: true, force: true });
  }
  await writeFile(join(out, `census-${values.set}-${index}.json`), JSON.stringify(results) + "\n");
  console.log(report(results));
}

if (import.meta.main) await main();
