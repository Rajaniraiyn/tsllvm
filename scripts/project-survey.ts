// Real-project readiness survey: compile pinned packages and applications with
// tsllvm, run them against Node, and record compile/run cost. CI-only; see
// .github/workflows/project-survey.yml and research/project-survey.md.
//
//   node scripts/project-survey.ts --tsllvm target/ci/tsllvm --shard 1/6 --out out/project-survey
//   node scripts/project-survey.ts --report out/project-survey --out out
//
// Every process runs under `timeout -s KILL` and GNU time. When passwordless sudo
// and systemd are present (GitHub runners), each one also runs in its own
// transient scope with MemoryMax and no swap, dropped back to the invoking user.
import { execFileSync, spawn } from "node:child_process";
import { existsSync } from "node:fs";
import { copyFile, mkdir, mkdtemp, readdir, readFile, rm, stat, writeFile } from "node:fs/promises";
import { request, Agent } from "node:http";
import { tmpdir } from "node:os";
import { dirname, join, relative, resolve } from "node:path";
import { parseArgs } from "node:util";
import { fetchPinned, hasDigest, parseShard, ROOT } from "./lib.ts";
import { type Lock, type LockedPackage } from "./project-survey-lock.ts";
import { type Project, type Tier, projects } from "./project-survey-manifest.ts";

const DRIVERS = join(ROOT, "conformance/project-survey/drivers");
const CACHE = join(ROOT, ".cache/project-survey");
const limits = {
  runSeconds: 60,
  runMemory: "4G",
  compileSeconds: 300,
  stretchCompileSeconds: 600,
  compileMemory: "8G",
  timingRuns: 3,
  loadSeconds: 5,
  loadConnections: 16,
};

// ---------------------------------------------------------------- staging

const lock = JSON.parse(await readFile(join(ROOT, "conformance/project-survey/lock.json"), "utf8")) as Lock;

async function cached(name: string, url: string, sha256: string): Promise<string> {
  const path = join(CACHE, name);
  const bytes = await readFile(path).catch(() => undefined);
  if (bytes && hasDigest(bytes, sha256)) return path;
  const fetched = await fetchPinned(url, sha256);
  await mkdir(dirname(path), { recursive: true });
  await writeFile(path, fetched);
  return path;
}

async function installPackages(packages: LockedPackage[], root: string): Promise<void> {
  for (const pkg of packages) {
    const file = await cached(`tarballs/${pkg.sha256}.tgz`, pkg.url, pkg.sha256);
    const dest = join(root, pkg.path);
    await mkdir(dest, { recursive: true });
    execFileSync("tar", ["-xzf", file, "-C", dest, "--strip-components=1", "--no-same-owner", "--no-same-permissions"]);
  }
}

let typescript: Promise<any> | undefined;
async function transpiler(work: string): Promise<any> {
  typescript ??= (async () => {
    const root = join(work, ".tools");
    await installPackages(lock.tools.typescript!, root);
    const { createRequire } = await import("node:module");
    return createRequire(join(root, "index.js"))("typescript");
  })();
  return typescript;
}

async function* walk(dir: string): AsyncGenerator<string> {
  for (const entry of await readdir(dir, { withFileTypes: true })) {
    const path = join(dir, entry.name);
    if (entry.isDirectory()) yield* walk(path);
    else if (entry.isFile()) yield path;
  }
}

/** Stage a project; returns the entry for tsllvm and the entry for Node. */
export async function stage(project: Project, cwd: string, work: string) {
  await mkdir(cwd, { recursive: true });
  if (project.npm) await installPackages(lock.npm[project.id]!, cwd);
  const source = lock.github[project.id];
  if (source) {
    for (const [path, sha256] of Object.entries(source.files)) {
      const file = await cached(`github/${source.revision}/${path}`,
        `https://raw.githubusercontent.com/${source.repo}/${source.revision}/${path}`, sha256);
      await mkdir(dirname(join(cwd, path)), { recursive: true });
      await copyFile(file, join(cwd, path));
    }
  }
  await copyFile(join(DRIVERS, project.driver), join(cwd, project.driver));
  let nodeEntry = project.driver;
  if (project.tier === 2) {
    // Node cannot run these sources as written (extensionless imports, enums);
    // the oracle is TypeScript's own CommonJS transpile of the same files.
    const ts = await transpiler(work);
    const oracle = join(cwd, ".oracle");
    for await (const file of walk(cwd)) {
      if (!file.endsWith(".ts") || file.endsWith(".d.ts") || file.startsWith(oracle)) continue;
      const { outputText } = ts.transpileModule(await readFile(file, "utf8"), {
        fileName: file,
        compilerOptions: {
          module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022, esModuleInterop: true,
          rewriteRelativeImportExtensions: true,
        },
      });
      const out = join(oracle, relative(cwd, file)).replace(/\.ts$/, ".js");
      await mkdir(dirname(out), { recursive: true });
      await writeFile(out, outputText);
    }
    await writeFile(join(oracle, "package.json"), '{"type":"commonjs"}\n');
    nodeEntry = join(".oracle", project.driver.replace(/\.ts$/, ".js"));
  }
  let sourceBytes = 0;
  let sourceFiles = 0;
  for await (const file of walk(cwd)) {
    if (/\.[cm]?[jt]s$/.test(file) && !/\.d\.[cm]?ts$/.test(file) && !file.includes("/.oracle/")) {
      sourceBytes += (await stat(file)).size;
      sourceFiles++;
    }
  }
  return { entry: project.driver, nodeEntry, sourceBytes, sourceFiles };
}

// ---------------------------------------------------------------- measuring

interface Measured {
  code: number | null;
  signal: string | null;
  stdout: string;
  stderr: string;
  /** Killed by the inner timeout. */
  timedOut: boolean;
  /** SIGKILL before the timeout: the memory limit (or another hard kill). */
  killed: boolean;
  wallS?: number;
  cpuS?: number;
  maxRssKb?: number;
}

// Scope properties: a hard memory cap without swap, and keep the scope alive after
// an OOM kill so the wrapper can still record what it measured.
let confinement: string[] | null | undefined;
/** Extra scope properties, or null when transient scopes are unavailable. */
function scopeProperties(): string[] | null {
  if (confinement === undefined) {
    confinement = null;
    for (const extra of [["-p", "OOMPolicy=continue"], []]) {
      try {
        execFileSync("sudo", ["-n", "systemd-run", "--scope", "--quiet", "-p", "MemoryMax=64M", "-p", "MemorySwapMax=0", ...extra, "--", "true"],
          { stdio: "ignore", timeout: 20_000 });
        confinement = extra;
        break;
      } catch { /* try the next property set, or run unconfined */ }
    }
  }
  return confinement;
}
const canConfine = () => scopeProperties() !== null;
// Microsecond wall clock and millisecond child CPU from bash, around the timeout.
const CLOCK = 'f=$1; shift; s=$EPOCHREALTIME; "$@"; c=$?; e=$EPOCHREALTIME; printf "%s %s\\n" "$s" "$e" > "$f"; times >> "$f"; exit $c';
const TIME = existsSync("/usr/bin/time") ? "/usr/bin/time" : undefined;

let sequence = 0;
interface Launch {
  done: Promise<Measured>;
  onStdout(listener: (text: string) => void): void;
}

function launch(cmd: string[], opts: { cwd: string; env: Record<string, string>; seconds: number; memory: string }): Launch {
  const timeFile = join(tmpdir(), `survey-time-${process.pid}-${sequence}`);
  const clockFile = join(tmpdir(), `survey-clock-${process.pid}-${sequence++}`);
  const timed = [...(TIME ? [TIME, "-o", timeFile, "-f", "%M"] : []),
    "bash", "-c", CLOCK, "bash", clockFile, "timeout", "-k", "5s", `${opts.seconds}s`, ...cmd];
  const envPairs = Object.entries(opts.env).map(([key, value]) => `${key}=${value}`);
  const argv = canConfine()
    ? ["sudo", "-n", "systemd-run", "--scope", "--quiet", "--collect",
      "-p", `MemoryMax=${opts.memory}`, "-p", "MemorySwapMax=0", ...scopeProperties()!, "--",
      "setpriv", `--reuid=${process.getuid!()}`, `--regid=${process.getgid!()}`, "--init-groups",
      "env", "-i", ...envPairs, ...timed]
    : ["env", "-i", ...envPairs, ...timed];
  const start = performance.now();
  const child = spawn(argv[0]!, argv.slice(1), { cwd: opts.cwd, detached: true, stdio: ["ignore", "pipe", "pipe"] });
  const out: Buffer[] = [];
  const err: Buffer[] = [];
  const listeners: ((text: string) => void)[] = [];
  let size = 0;
  const cap = 1 << 20;
  child.stdout.on("data", (b: Buffer) => {
    if (size < cap) out.push(b);
    size += b.length;
    for (const listener of listeners) listener(b.toString());
  });
  child.stderr.on("data", (b: Buffer) => {
    if (size < cap) err.push(b);
    size += b.length;
  });
  const guard = setTimeout(() => {
    try {
      process.kill(-child.pid!, "SIGKILL");
    } catch { /* the confined tree belongs to root until setpriv */ }
  }, (opts.seconds + 60) * 1000);
  const done = new Promise<Measured>((resolveDone, fail) => {
    child.on("error", fail);
    child.on("close", async (code, signal) => {
      clearTimeout(guard);
      const elapsed = (performance.now() - start) / 1000;
      const timedOut = code === 124 || ((code === 137 || signal !== null) && elapsed >= opts.seconds - 0.5);
      const result: Measured = {
        code, signal,
        stdout: Buffer.concat(out).toString(),
        stderr: Buffer.concat(err).toString(),
        timedOut,
        // The kernel OOM kill (SIGKILL, 137), or systemd stopping the scope (SIGTERM on the wrapper).
        killed: !timedOut && (code === 137 || signal === "SIGKILL" || signal === "SIGTERM"),
      };
      const [rss, clock] = await Promise.all([timeFile, clockFile].map((file) => readFile(file, "utf8").catch(() => "")));
      await Promise.all([timeFile, clockFile].map((file) => rm(file, { force: true })));
      const peak = Number(rss.trim().split("\n").at(-1));
      if (rss && Number.isFinite(peak)) result.maxRssKb = peak;
      const [span, , children] = clock.trim().split("\n");
      const [begin, end] = (span ?? "").split(" ").map(Number);
      result.wallS = begin && end ? Math.round((end - begin) * 1e6) / 1e6 : Math.round(elapsed * 1000) / 1000;
      const cpu = (children ?? "").split(" ").map((part) => /^(\d+)m([\d.]+)s$/.exec(part)).filter((m) => m !== null)
        .reduce((sum, m) => sum + Number(m[1]) * 60 + Number(m[2]), 0);
      if (children) result.cpuS = Math.round(cpu * 1000) / 1000;
      resolveDone(result);
    });
  });
  return { done, onStdout: (listener) => listeners.push(listener) };
}

export const measure = (cmd: string[], opts: Parameters<typeof launch>[1]) => launch(cmd, opts).done;

function baseEnv(project: Project): Record<string, string> {
  const env: Record<string, string> = {
    PATH: process.env.PATH ?? "/usr/bin:/bin",
    HOME: process.env.HOME ?? "/tmp",
    TZ: "UTC",
    LC_ALL: "C",
    NO_COLOR: "1",
    ...project.env,
  };
  for (const key of ["LD_LIBRARY_PATH", "TMPDIR", "XDG_CACHE_HOME"]) {
    if (process.env[key]) env[key] = process.env[key]!;
  }
  for (const [key, value] of Object.entries(process.env)) {
    if (key.startsWith("TSLLVM_") && value !== undefined) env[key] = value;
  }
  return env;
}

// ---------------------------------------------------------------- classifying

export type CompileStatus = "ok" | "unsupported" | "node-api" | "compiler-error" | "timeout" | "memory" | "crash";
const apiPattern = /built-in (?:module|export)|\bprocess\.|the global `|\bconsole\.|node:|\bIntl\b|globalThis|\brequire\b|import\.meta/;

export function firstDiagnostic(stderr: string): string | undefined {
  const lines = stderr.split("\n").map((line) => line.trim()).filter(Boolean);
  const error = lines.find((line) => /\berror(?:\[[A-Z0-9]+\])?:/.test(line)) ??
    lines.find((line) => /panicked at|Error:|error/i.test(line)) ?? lines[0];
  return error?.slice(0, 400);
}

/** Strip the location so the same cause groups across projects. */
export function blockerKey(diagnostic: string): string {
  return diagnostic
    .replace(/^.*?:\d+:\d+: /, "")
    .replace(/^error(?:\[[A-Z0-9]+\])?: /, "")
    .replace(/\S*\/tsllvm-survey-[^/]+\/[^/]+\//g, "")
    .replace(/\S*\/node_modules\//g, "node_modules/")
    .slice(0, 200);
}

/** Every distinct source diagnostic, so later blockers are visible too. */
export function allDiagnostics(stderr: string): string[] {
  const keys = stderr.split("\n").filter((line) => /\berror(?:\[[A-Z0-9]+\])?:/.test(line)).map(blockerKey);
  return [...new Set(keys)].slice(0, 40);
}

export function classifyCompile(m: Measured): { status: CompileStatus; diagnostic?: string; diagnostics?: string[] } {
  if (m.timedOut) return { status: "timeout" };
  if (m.killed) return { status: "memory", diagnostic: "killed at the compiler memory limit" };
  if (m.code === 0) return { status: "ok" };
  const diagnostic = firstDiagnostic(m.stderr);
  const diagnostics = allDiagnostics(m.stderr);
  if (m.signal || (m.code !== null && m.code >= 128) || m.code === 101 || /panicked at/.test(m.stderr)) {
    const tail = m.stderr.trim().split("\n").filter((line) => !line.startsWith("timeout: ")).slice(-6).join(" | ");
    return { status: "crash", diagnostic: `exit ${m.code ?? m.signal}: ${tail || "no output"}`.slice(0, 600) };
  }
  const construct = diagnostic && /not supported yet: (.+)$/.exec(diagnostic)?.[1];
  if (construct) return { status: apiPattern.test(construct) ? "node-api" : "unsupported", diagnostic, diagnostics };
  return { status: "compiler-error", diagnostic: diagnostic ?? `exit ${m.code}`, diagnostics };
}

export type RunStatus = "match" | "mismatch" | "crash" | "timeout" | "memory";
export function compareRuns(want: Measured, got: Measured): { status: RunStatus; difference?: string } {
  if (got.timedOut) return { status: "timeout" };
  if (got.killed) return { status: "memory", difference: "killed at the memory limit" };
  if (got.signal || (got.code !== null && got.code >= 128 && want.code !== got.code))
    return { status: "crash", difference: firstDiagnostic(got.stderr) ?? `exit ${got.code ?? got.signal}` };
  for (const stream of ["stdout", "stderr"] as const) {
    if (want[stream] === got[stream]) continue;
    const a = want[stream].split("\n");
    const b = got[stream].split("\n");
    const i = a.findIndex((line, index) => line !== b[index]);
    const at = i === -1 ? a.length : i;
    return {
      status: "mismatch",
      difference: `${stream} line ${at + 1}: Node ${JSON.stringify((a[at] ?? "<end>").slice(0, 160))}, ` +
        `native ${JSON.stringify((b[at] ?? "<end>").slice(0, 160))}`,
    };
  }
  if (want.code !== got.code) return { status: "mismatch", difference: `exit status: Node ${want.code}, native ${got.code}` };
  return { status: "match" };
}

// ---------------------------------------------------------------- running

interface Cost { wallS?: number; cpuS?: number; maxRssKb?: number }
const median = (values: number[]) => values.length ? [...values].sort((a, b) => a - b)[values.length >> 1] : undefined;
function summarizeCost(runs: Measured[]): Cost {
  return {
    wallS: median(runs.flatMap(({ wallS }) => wallS === undefined ? [] : [wallS])),
    cpuS: median(runs.flatMap(({ cpuS }) => cpuS === undefined ? [] : [cpuS])),
    maxRssKb: median(runs.flatMap(({ maxRssKb }) => maxRssKb === undefined ? [] : [maxRssKb])),
  };
}

interface CompileResult extends Cost {
  encoding: string;
  status: CompileStatus;
  diagnostic?: string;
  diagnostics?: string[];
  exeBytes?: number;
  sections?: Record<string, number>;
  topSymbols?: [string, number][];
  strippedBytes?: number;
}
interface ServerResult {
  responses?: string[];
  requests?: number;
  rps?: number;
  p50Ms?: number;
  p99Ms?: number;
  errors?: number;
  cost?: Cost;
  failure?: string;
}
export interface ProjectResult {
  id: string;
  tier: Tier;
  kind: Project["kind"];
  stretch: boolean;
  packages: number;
  sourceFiles: number;
  sourceBytes: number;
  outcome: string;
  blocker?: string;
  blockerClass?: string;
  oracle?: { code: number | null; detail?: string };
  node?: Cost;
  compile?: CompileResult;
  native?: Cost & { status: RunStatus; difference?: string };
  jsProbe?: { status: CompileStatus; diagnostic?: string; run?: RunStatus };
  encodings?: (CompileResult & { run?: Cost & { status: RunStatus; difference?: string } })[];
  server?: { node?: ServerResult; native?: ServerResult };
  threads?: { workers: number; node?: Cost; native?: Cost & { status?: RunStatus } }[];
  long?: { scale: number; node?: Cost; native?: Cost & { status?: RunStatus } }[];
  seconds: number;
}

/** Section sizes and the largest symbols, to see what dominates an executable. */
export function sizeBreakdown(exe: string): { sections?: Record<string, number>; topSymbols?: [string, number][] } {
  try {
    const sections: Record<string, number> = {};
    for (const line of execFileSync("size", ["-A", exe], { encoding: "utf8" }).split("\n")) {
      const [name, bytes] = line.trim().split(/\s+/);
      if (name?.startsWith(".") && Number(bytes) >= 64 * 1024) sections[name] = Number(bytes);
    }
    const topSymbols = execFileSync("nm", ["-S", "--size-sort", exe], { encoding: "utf8", maxBuffer: 256 << 20, stdio: ["ignore", "pipe", "ignore"] })
      .trim().split("\n").slice(-10).reverse().map((line) => {
        const [, size, , name] = line.split(" ");
        return [name ?? "", Number.parseInt(size ?? "0", 16)] as [string, number];
      }).filter(([name]) => name);
    return { sections, topSymbols };
  } catch {
    return {};
  }
}

async function compile(compiler: string, entry: string, exe: string, project: Project, cwd: string, encoding?: string) {
  const args = [compiler, "build", entry, "-o", exe, ...(encoding ? ["-C", `value-encoding=${encoding}`] : [])];
  const m = await measure(args, {
    cwd,
    env: baseEnv(project),
    seconds: project.stretch ? limits.stretchCompileSeconds : limits.compileSeconds,
    memory: limits.compileMemory,
  });
  const verdict = classifyCompile(m);
  const result: CompileResult = { encoding: encoding ?? "nanbox", ...verdict, wallS: m.wallS, cpuS: m.cpuS, maxRssKb: m.maxRssKb };
  if (verdict.status === "ok" && existsSync(join(cwd, exe))) {
    result.exeBytes = (await stat(join(cwd, exe))).size;
    try {
      execFileSync("strip", ["-o", join(cwd, exe + ".stripped"), join(cwd, exe)]);
      result.strippedBytes = (await stat(join(cwd, exe + ".stripped"))).size;
      await rm(join(cwd, exe + ".stripped"));
    } catch { /* strip is optional */ }
    if (!encoding) Object.assign(result, sizeBreakdown(join(cwd, exe)));
  }
  return result;
}

async function runTimed(cmd: string[], project: Project, cwd: string, first: Measured, times: number) {
  const runs = [first];
  for (let i = 1; i < times; i++) runs.push(await measure(cmd, { cwd, env: baseEnv(project), seconds: limits.runSeconds, memory: limits.runMemory }));
  return summarizeCost(runs);
}

async function surveyRun(project: Project, cwd: string, entries: { entry: string; nodeEntry: string }, compiler: string, result: ProjectResult) {
  const args = project.args ?? [];
  const env = baseEnv(project);
  const nodeCmd = [process.execPath, entries.nodeEntry, ...args];
  const want = await measure(nodeCmd, { cwd, env, seconds: limits.runSeconds, memory: limits.runMemory });
  if (want.code !== 0 || want.timedOut || want.killed) {
    result.oracle = { code: want.code, detail: firstDiagnostic(want.stderr) };
  }
  if (project.tier === 2) {
    // Separate TypeScript syntax and resolution from the rest: compile TypeScript's own CommonJS output too.
    const probe = await compile(compiler, entries.nodeEntry, "survey-js.exe", project, cwd);
    result.jsProbe = { status: probe.status, diagnostic: probe.diagnostic && (probe.status === "crash" ? probe.diagnostic : blockerKey(probe.diagnostic)) };
    if (probe.status === "ok") {
      const got = await measure(["./survey-js.exe", ...args], { cwd, env, seconds: limits.runSeconds, memory: limits.runMemory });
      result.jsProbe.run = compareRuns(want, got).status;
    }
  }
  result.compile = await compile(compiler, entries.entry, "survey.exe", project, cwd);
  if (result.compile.status !== "ok") return;
  const native = ["./survey.exe", ...args];
  const got = await measure(native, { cwd, env, seconds: limits.runSeconds, memory: limits.runMemory });
  const verdict = compareRuns(want, got);
  if (verdict.status !== "match") {
    result.node = summarizeCost([want]);
    result.native = { ...verdict, ...summarizeCost([got]) };
    return;
  }
  result.node = await runTimed(nodeCmd, project, cwd, want, limits.timingRuns);
  result.native = { ...verdict, ...await runTimed(native, project, cwd, got, limits.timingRuns) };
  result.encodings = [];
  const jsc = await compile(compiler, entries.entry, "survey-jsc.exe", project, cwd, "jsc");
  result.encodings.push(jsc);
  if (jsc.status === "ok") {
    const cmd = ["./survey-jsc.exe", ...args];
    const first = await measure(cmd, { cwd, env, seconds: limits.runSeconds, memory: limits.runMemory });
    const check = compareRuns(want, first);
    jsc.run = { ...check, ...(check.status === "match" ? await runTimed(cmd, project, cwd, first, limits.timingRuns) : summarizeCost([first])) };
  }
}

function httpCall(port: number, agent: Agent, method: string, path: string, body?: string): Promise<{ status: number; text: string }> {
  return new Promise((resolveCall, fail) => {
    const req = request({ host: "127.0.0.1", port, method, path, agent, headers: body ? { "content-type": "application/json" } : {} },
      (res) => {
        const chunks: Buffer[] = [];
        res.on("data", (c: Buffer) => chunks.push(c));
        res.on("end", () => resolveCall({ status: res.statusCode ?? 0, text: Buffer.concat(chunks).toString() }));
        res.on("error", fail);
      });
    req.setTimeout(5_000, () => req.destroy(new Error("request timeout")));
    req.on("error", fail);
    req.end(body);
  });
}

let nextPort = 20_000 + (process.pid % 20_000);
async function serve(cmd: string[], project: Project, cwd: string): Promise<ServerResult> {
  const port = nextPort++;
  const running = launch(cmd, { cwd, env: { ...baseEnv(project), PORT: String(port) }, seconds: limits.runSeconds, memory: limits.runMemory });
  let ready: () => void;
  const listening = new Promise<void>((r) => (ready = r));
  let seen = "";
  running.onStdout((text) => {
    seen += text;
    if (seen.includes("listening")) ready();
  });
  const outcome = await Promise.race([
    listening.then(() => "ready" as const),
    running.done.then(() => "exited" as const),
    new Promise<"slow">((r) => setTimeout(() => r("slow"), 20_000)),
  ]);
  if (outcome !== "ready") {
    const m = outcome === "exited" ? await running.done : undefined;
    return { failure: outcome === "slow" ? "server did not report listening within 20 s" : `server exited: ${firstDiagnostic(m!.stderr) ?? `exit ${m!.code}`}` };
  }
  const agent = new Agent({ keepAlive: true, maxSockets: limits.loadConnections });
  const result: ServerResult = { responses: [] };
  try {
    for (const [method, path, body] of [["GET", "/"], ["GET", "/json?n=3"], ["POST", "/echo", '{"a":[1,2,3]}'], ["GET", "/missing"]] as const) {
      const r = await httpCall(port, agent, method, path, body);
      result.responses!.push(`${method} ${path} -> ${r.status} ${r.text}`);
    }
    const latencies: number[] = [];
    let errors = 0;
    const end = performance.now() + limits.loadSeconds * 1000;
    await Promise.all(Array.from({ length: limits.loadConnections }, async () => {
      while (performance.now() < end) {
        const t = performance.now();
        try {
          await httpCall(port, agent, "GET", "/json?n=10");
          latencies.push(performance.now() - t);
        } catch {
          errors++;
          if (errors > 100) return;
        }
      }
    }));
    latencies.sort((a, b) => a - b);
    result.requests = latencies.length;
    result.rps = Math.round(latencies.length / limits.loadSeconds);
    result.p50Ms = Math.round((latencies[latencies.length >> 1] ?? 0) * 100) / 100;
    result.p99Ms = Math.round((latencies[Math.floor(latencies.length * 0.99)] ?? 0) * 100) / 100;
    result.errors = errors;
    await httpCall(port, agent, "GET", "/quit").catch(() => undefined);
  } catch (error) {
    result.failure = `client: ${(error as Error).message}`;
  } finally {
    agent.destroy();
  }
  const m = await running.done;
  result.cost = summarizeCost([m]);
  return result;
}

async function surveyServer(project: Project, cwd: string, entries: { entry: string; nodeEntry: string }, compiler: string, result: ProjectResult) {
  result.server = { node: await serve([process.execPath, entries.nodeEntry], project, cwd) };
  if (result.server.node!.failure) result.oracle = { code: null, detail: result.server.node!.failure };
  result.compile = await compile(compiler, entries.entry, "survey.exe", project, cwd);
  if (result.compile.status !== "ok") return;
  const native = await serve(["./survey.exe"], project, cwd);
  result.server.native = native;
  const same = native.responses?.join("\n") === result.server.node!.responses?.join("\n");
  result.native = native.failure
    ? { status: "crash", difference: native.failure }
    : same ? { status: "match" } : { status: "mismatch", difference: "HTTP responses differ" };
}

async function surveyScaled(project: Project, cwd: string, entries: { entry: string; nodeEntry: string }, compiler: string, result: ProjectResult) {
  const env = baseEnv(project);
  const steps = project.kind === "threads" ? [1, 2, 4] : [1, 10];
  const wants = new Map<number, Measured>();
  const rows: { scale: number; node?: Cost; native?: Cost & { status?: RunStatus } }[] = [];
  for (const n of steps) {
    const cmd = [process.execPath, entries.nodeEntry, String(n)];
    const m = await measure(cmd, { cwd, env, seconds: limits.runSeconds * 2, memory: limits.runMemory });
    wants.set(n, m);
    if ((m.code !== 0 || m.timedOut || m.killed) && !result.oracle) result.oracle = { code: m.code, detail: firstDiagnostic(m.stderr) };
    rows.push({ scale: n, node: m.code === 0 ? await runTimed(cmd, project, cwd, m, project.kind === "long" ? 1 : limits.timingRuns) : summarizeCost([m]) });
  }
  result.compile = await compile(compiler, entries.entry, "survey.exe", project, cwd);
  if (result.compile.status === "ok") {
    let worst: ReturnType<typeof compareRuns> = { status: "match" };
    for (const row of rows) {
      const cmd = ["./survey.exe", String(row.scale)];
      const got = await measure(cmd, { cwd, env, seconds: limits.runSeconds * 2, memory: limits.runMemory });
      const verdict = compareRuns(wants.get(row.scale)!, got);
      row.native = { status: verdict.status, ...(verdict.status === "match" ? await runTimed(cmd, project, cwd, got, project.kind === "long" ? 1 : limits.timingRuns) : summarizeCost([got])) };
      if (worst.status === "match" && verdict.status !== "match") worst = verdict;
    }
    result.native = { ...worst, ...rows[0]!.native };
  }
  if (project.kind === "threads") result.threads = rows.map(({ scale, ...row }) => ({ workers: scale, ...row }));
  else result.long = rows;
}

export function outcomeOf(result: ProjectResult): { outcome: string; blocker?: string; blockerClass?: string } {
  if (result.oracle) return { outcome: "oracle-failed", blocker: `Node oracle failed: ${result.oracle.detail ?? result.oracle.code}`, blockerClass: "harness" };
  const compile = result.compile;
  if (!compile) return { outcome: "not-run" };
  if (compile.status !== "ok") {
    const blocker = compile.status === "timeout"
      ? `compile exceeded ${result.stretch ? limits.stretchCompileSeconds : limits.compileSeconds} s`
      : compile.diagnostic ? blockerKey(compile.diagnostic) : compile.status;
    return { outcome: `compile-${compile.status}`, blocker, blockerClass: compile.status };
  }
  const native = result.native;
  if (!native) return { outcome: "not-run" };
  if (native.status === "match") return { outcome: "match" };
  return { outcome: `run-${native.status}`, blocker: native.difference ? blockerKey(native.difference) : native.status, blockerClass: `run-${native.status}` };
}

async function surveyProject(project: Project, compiler: string, work: string): Promise<ProjectResult> {
  const start = performance.now();
  const cwd = join(work, project.id);
  const result: ProjectResult = {
    id: project.id, tier: project.tier, kind: project.kind, stretch: project.stretch ?? false,
    packages: lock.npm[project.id]?.length ?? 0, sourceFiles: 0, sourceBytes: 0, outcome: "not-run", seconds: 0,
  };
  try {
    const entries = await stage(project, cwd, work);
    result.sourceBytes = entries.sourceBytes;
    result.sourceFiles = entries.sourceFiles;
    if (project.kind === "run") await surveyRun(project, cwd, entries, compiler, result);
    else if (project.kind === "server") await surveyServer(project, cwd, entries, compiler, result);
    else await surveyScaled(project, cwd, entries, compiler, result);
    Object.assign(result, outcomeOf(result));
  } catch (error) {
    result.outcome = "harness-error";
    result.blocker = `harness: ${(error as Error).message}`;
    result.blockerClass = "harness";
  } finally {
    await rm(cwd, { recursive: true, force: true });
  }
  result.seconds = Math.round((performance.now() - start) / 100) / 10;
  return result;
}

/** Greedy longest-first assignment so stretch projects spread over shards. */
export function assign(list: Project[], count: number): Project[][] {
  const cost = (p: Project) => (p.stretch ? 12 : p.kind === "long" || p.kind === "threads" ? 3 : p.kind === "server" ? 2 : 1);
  const shards = Array.from({ length: count }, () => ({ load: 0, projects: [] as Project[] }));
  for (const project of [...list].sort((a, b) => cost(b) - cost(a) || a.id.localeCompare(b.id))) {
    const shard = shards.reduce((best, s) => (s.load < best.load ? s : best));
    shard.load += cost(project);
    shard.projects.push(project);
  }
  return shards.map(({ projects: assigned }) => assigned);
}

// ---------------------------------------------------------------- reporting

const fmt = (value: number | undefined, digits = 2) => (value === undefined ? "" : value.toFixed(digits));
const mb = (kb?: number) => (kb === undefined ? "" : (kb / 1024).toFixed(1));
const kib = (bytes?: number) => (bytes === undefined ? "" : (bytes / 1024).toFixed(0));
const ratio = (a?: number, b?: number) => (a === undefined || b === undefined || b === 0 ? "" : `${(a / b).toFixed(2)}x`);
const cell = (text?: string) => (text ?? "").replaceAll("|", "\\|").replaceAll("\n", " ");

export function report(results: ProjectResult[], meta: Record<string, string>): string {
  const byTier = Map.groupBy(results, ({ tier }) => tier);
  const tierNames: Record<number, string> = { 1: "1 libraries", 2: "2 TypeScript sources", 3: "3 applications and tools", 4: "4 long-running" };
  const compiled = (r: ProjectResult) => r.compile?.status === "ok";
  const ran = (r: ProjectResult) => r.native !== undefined && !["crash", "timeout", "memory"].includes(r.native.status);
  const matched = (r: ProjectResult) => r.outcome === "match";
  const lines: string[] = [
    "# Real-project readiness survey",
    "",
    ...Object.entries(meta).map(([key, value]) => `- ${key}: ${value}`),
    "",
    "## Headline",
    "",
    "| Tier | Attempted | Compiled | Ran | Matched Node | Oracle or harness failures |",
    "| --- | ---: | ---: | ---: | ---: | ---: |",
  ];
  const row = (label: string, list: ProjectResult[]) =>
    `| ${label} | ${list.length} | ${list.filter(compiled).length} | ${list.filter(ran).length} | ${list.filter(matched).length} | ${list.filter((r) => r.blockerClass === "harness").length} |`;
  for (const tier of [1, 2, 3, 4]) lines.push(row(tierNames[tier]!, byTier.get(tier as Tier) ?? []));
  lines.push(row("**Total**", results), "");

  const blockers = Map.groupBy(results.filter((r) => r.blocker && r.blockerClass !== "harness"), (r) => r.blocker!);
  lines.push("## First blockers", "", "Each project counts once, for its first blocker.", "",
    "| # | First blocker | Class | Projects | Which |", "| ---: | --- | --- | ---: | --- |");
  [...blockers].sort((a, b) => b[1].length - a[1].length || a[0].localeCompare(b[0])).forEach(([blocker, list], i) =>
    lines.push(`| ${i + 1} | ${cell(blocker)} | ${list[0]!.blockerClass} | ${list.length} | ${list.map((r) => r.id).join(", ")} |`));
  lines.push("");

  const later = Map.groupBy(results.flatMap((r) => (r.compile?.diagnostics ?? []).map((key) => ({ key, id: r.id }))), ({ key }) => key);
  if (later.size) {
    lines.push("## Every reported compile diagnostic", "",
      "Counts projects whose compile reported the diagnostic at any position, not only first.", "",
      "| Diagnostic | Projects | Which |", "| --- | ---: | --- |");
    for (const [key, list] of [...later].sort((a, b) => b[1].length - a[1].length || a[0].localeCompare(b[0])).slice(0, 60)) {
      lines.push(`| ${cell(key)} | ${list.length} | ${list.map(({ id }) => id).join(", ")} |`);
    }
    lines.push("");
  }

  lines.push("## Per project", "",
    "| Project | Tier | Packages | Source KiB | Outcome | Compile s | Compile RSS MB | Exe KiB (stripped) | First blocker |",
    "| --- | ---: | ---: | ---: | --- | ---: | ---: | ---: | --- |");
  for (const r of results) {
    lines.push(`| ${r.id}${r.stretch ? " (stretch)" : ""} | ${r.tier} | ${r.packages} | ${kib(r.sourceBytes)} | ${r.outcome} | ${fmt(r.compile?.wallS)} | ${mb(r.compile?.maxRssKb)} | ${kib(r.compile?.strippedBytes ?? r.compile?.exeBytes)} | ${cell(r.blocker)} |`);
  }
  lines.push("");

  const perf = results.filter((r) => r.kind === "run" && r.native?.status === "match");
  lines.push("## Matched programs versus Node", "",
    `Median of ${limits.timingRuns} runs each on one CI runner. Wall time from bash EPOCHREALTIME around the process, CPU (user+sys) from bash times, peak RSS from GNU time.`, "",
    "| Project | Node wall s | Native wall s | Wall ratio | Node CPU s | Native CPU s | Node RSS MB | Native RSS MB | jsc wall s | jsc result |",
    "| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- |");
  for (const r of perf) {
    const jsc = r.encodings?.[0];
    lines.push(`| ${r.id} | ${fmt(r.node?.wallS, 3)} | ${fmt(r.native?.wallS, 3)} | ${ratio(r.native?.wallS, r.node?.wallS)} | ${fmt(r.node?.cpuS, 3)} | ${fmt(r.native?.cpuS, 3)} | ${mb(r.node?.maxRssKb)} | ${mb(r.native?.maxRssKb)} | ${fmt(jsc?.run?.wallS, 3)} | ${jsc ? (jsc.status === "ok" ? jsc.run?.status ?? "" : `compile ${jsc.status}`) : ""} |`);
  }
  lines.push("");

  const servers = results.filter((r) => r.server);
  if (servers.length) {
    lines.push("## HTTP throughput", "", `${limits.loadConnections} keep-alive connections for ${limits.loadSeconds} s from a Node client on the same runner.`, "",
      "| Project | Engine | Requests/s | p50 ms | p99 ms | Errors | Server CPU s | Server RSS MB | Failure |", "| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | --- |");
    for (const r of servers) {
      for (const engine of ["node", "native"] as const) {
        const s = r.server![engine];
        if (s) lines.push(`| ${r.id} | ${engine} | ${s.rps ?? ""} | ${fmt(s.p50Ms)} | ${fmt(s.p99Ms)} | ${s.errors ?? ""} | ${fmt(s.cost?.cpuS)} | ${mb(s.cost?.maxRssKb)} | ${cell(s.failure)} |`);
      }
    }
    lines.push("");
  }
  const threads = results.filter((r) => r.threads);
  if (threads.length) {
    lines.push("## Thread scaling", "", "| Project | Workers | Node wall s | Node speedup | Native wall s | Native speedup |", "| --- | ---: | ---: | ---: | ---: | ---: |");
    for (const r of threads) {
      const base = r.threads![0]!;
      for (const t of r.threads!) {
        lines.push(`| ${r.id} | ${t.workers} | ${fmt(t.node?.wallS, 3)} | ${ratio(base.node?.wallS, t.node?.wallS)} | ${fmt(t.native?.wallS, 3)} | ${ratio(base.native?.wallS, t.native?.wallS)} |`);
      }
    }
    lines.push("");
  }
  const long = results.filter((r) => r.long);
  if (long.length) {
    lines.push("## Long-running behaviour", "", "RSS growth is peak RSS at scale 10 over scale 1. Throughput is scale units per second at scale 10.", "",
      "| Project | Engine | Wall s x1 | Wall s x10 | RSS MB x1 | RSS MB x10 | RSS growth | Units/s x10 | Status x10 |", "| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | --- |");
    for (const r of long) {
      for (const engine of ["node", "native"] as const) {
        const [one, ten] = [r.long![0]?.[engine], r.long![1]?.[engine]];
        if (!one && !ten) continue;
        lines.push(`| ${r.id} | ${engine} | ${fmt(one?.wallS)} | ${fmt(ten?.wallS)} | ${mb(one?.maxRssKb)} | ${mb(ten?.maxRssKb)} | ${ratio(ten?.maxRssKb, one?.maxRssKb)} | ${ten?.wallS ? fmt(10 / ten.wallS, 1) : ""} | ${engine === "native" ? (ten as { status?: string } | undefined)?.status ?? "" : ""} |`);
      }
    }
    lines.push("");
  }
  const compiles = results.filter((r) => r.compile?.wallS !== undefined);
  lines.push("## Compiler cost", "", "| Project | Status | Source KiB | Wall s | CPU s | Peak RSS MB | Exe KiB | Stripped KiB |", "| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |");
  for (const r of compiles) lines.push(`| ${r.id} | ${r.compile!.status} | ${kib(r.sourceBytes)} | ${fmt(r.compile!.wallS)} | ${fmt(r.compile!.cpuS)} | ${mb(r.compile!.maxRssKb)} | ${kib(r.compile!.exeBytes)} | ${kib(r.compile!.strippedBytes)} |`);
  lines.push("");
  const probes = results.filter((r) => r.jsProbe);
  if (probes.length) {
    lines.push("## TypeScript sources: the same program after `typescript` transpile", "",
      "Compiling TypeScript's CommonJS output separates TypeScript syntax and resolution from later blockers.", "",
      "| Project | .ts outcome | Transpiled JS compile | Transpiled JS run | JS diagnostic |", "| --- | --- | --- | --- | --- |");
    for (const r of probes) lines.push(`| ${r.id} | ${r.outcome} | ${r.jsProbe!.status} | ${r.jsProbe!.run ?? ""} | ${cell(r.jsProbe!.diagnostic)} |`);
    lines.push("");
  }
  const sized = results.filter((r) => r.compile?.sections);
  if (sized.length) {
    lines.push("## Executable composition", "", "Sections of at least 64 KiB, and the three largest symbols.", "",
      "| Project | Sections KiB | Largest symbols KiB |", "| --- | --- | --- |");
    for (const r of sized) {
      lines.push(`| ${r.id} | ${Object.entries(r.compile!.sections!).map(([name, bytes]) => `${name} ${kib(bytes)}`).join(", ")} | ${(r.compile!.topSymbols ?? []).slice(0, 3).map(([name, bytes]) => `${cell(name).slice(0, 60)} ${kib(bytes)}`).join(", ")} |`);
    }
    lines.push("");
  }
  const harness = results.filter((r) => r.blockerClass === "harness");
  if (harness.length) {
    lines.push("## Oracle and harness failures", "", ...harness.map((r) => `- ${r.id}: ${cell(r.blocker)}`), "");
  }
  return lines.join("\n");
}

// ---------------------------------------------------------------- main

async function main() {
  const { values } = parseArgs({
    options: {
      tsllvm: { type: "string", default: join(ROOT, "target/ci/tsllvm") },
      shard: { type: "string", default: "1/1" },
      project: { type: "string", multiple: true },
      out: { type: "string", default: join(ROOT, "out/project-survey") },
      report: { type: "string" },
      stage: { type: "string" },
    },
  });
  const out = resolve(values.out!);
  await mkdir(out, { recursive: true });
  if (values.report) {
    const results: ProjectResult[] = [];
    for await (const file of walk(resolve(values.report))) {
      if (/shard-\d+\.json$/.test(file)) results.push(...(JSON.parse(await readFile(file, "utf8")) as { results: ProjectResult[] }).results);
    }
    const order = new Map(projects.map(({ id }, i) => [id, i]));
    results.sort((a, b) => order.get(a.id)! - order.get(b.id)!);
    const meta: Record<string, string> = {
      Date: new Date().toISOString().slice(0, 10),
      Commit: process.env.SURVEY_COMMIT ?? execFileSync("git", ["rev-parse", "HEAD"], { cwd: ROOT, encoding: "utf8" }).trim(),
      Runner: process.env.SURVEY_RUNNER ?? "local",
      Node: process.version,
      Limits: `compile ${limits.compileSeconds} s (stretch ${limits.stretchCompileSeconds} s) / ${limits.compileMemory}, run ${limits.runSeconds} s / ${limits.runMemory}`,
    };
    const markdown = report(results, meta);
    await writeFile(join(out, "project-survey.md"), markdown + "\n");
    await writeFile(join(out, "project-survey.json"), JSON.stringify({ meta, results }, null, 1) + "\n");
    console.log(markdown);
    return;
  }
  const selected = values.project?.length ? projects.filter(({ id }) => values.project!.includes(id)) : projects;
  if (values.stage) {
    const work = resolve(values.stage);
    for (const project of selected) await stage(project, join(work, project.id), work);
    return;
  }
  const [index, count] = parseShard(values.shard!, "--shard");
  const mine = values.project?.length ? selected : assign(selected, count)[index - 1]!;
  const compiler = resolve(values.tsllvm!);
  console.log(`confined: ${JSON.stringify(scopeProperties())}, GNU time: ${TIME !== undefined}, projects: ${mine.map(({ id }) => id).join(", ")}`);
  const work = await mkdtemp(join(tmpdir(), "tsllvm-survey-"));
  const results: ProjectResult[] = [];
  try {
    for (const project of mine) {
      const result = await surveyProject(project, compiler, work);
      console.log(`${result.id}: ${result.outcome}${result.blocker ? ` — ${result.blocker}` : ""} (${result.seconds} s)`);
      results.push(result);
      await writeFile(join(out, `shard-${index}.json`), JSON.stringify({ results }, null, 1) + "\n");
    }
  } finally {
    await rm(work, { recursive: true, force: true });
  }
}

if (import.meta.main) await main();
