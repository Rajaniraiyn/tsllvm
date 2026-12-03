import { mkdirSync, mkdtempSync, rmSync, writeFileSync } from "node:fs";
import { arch, cpus, release } from "node:os";
import { join, resolve } from "node:path";
import { parseArgs } from "node:util";
import { nodeEnv } from "./differential.ts";
import { ROOT, run } from "./lib.ts";

if (process.platform !== "linux") throw new Error("The io_uring comparison requires Linux");
const { values } = parseArgs({
  options: {
    tsllvm: { type: "string", default: join(ROOT, "target/ci/tsllvm") },
    runs: { type: "string", default: "11" },
  },
});
const runs = Number(values.runs);
if (!Number.isSafeInteger(runs) || runs < 1) throw new Error("--runs must be a positive integer");

const source = join(ROOT, "tests/e2e/node/fs/unlink-batches/main.mjs");
const out = join(ROOT, "out");
const scratch = process.env.TMPDIR || out;
mkdirSync(scratch, { recursive: true });
const work = mkdtempSync(join(scratch, "tsllvm-io-bench-"));
const executable = join(work, "unlink");
const modes = ["default", "pool"] as const;
type Mode = typeof modes[number];

async function execute(command: string[], env = nodeEnv) {
  const result = await run(command, { cwd: work, env, timeoutMs: 120_000 });
  if (result.code !== 0 || result.timedOut)
    throw new Error(`${command.join(" ")}: ${result.timedOut ? "timed out" : result.code}\n${result.stderr}`);
  return result;
}

function workload(stdout: Buffer) {
  const [checksum, line] = stdout.toString().trimEnd().split("\n");
  const operationCount = Number(/^removed (\d+)$/.exec(checksum ?? "")?.[1]);
  const latencies = /^latency ns (\d+(?:,\d+)*)$/.exec(line ?? "")?.[1]?.split(",").map(Number);
  if (!latencies || latencies.length !== operationCount || latencies.some((value) => !Number.isSafeInteger(value)))
    throw new Error(`Invalid unlink benchmark output: ${stdout}`);
  return { operationCount, latencies };
}

function providerStats(stderr: Buffer) {
  const counters = /^tsllvm-io wakeups=(\d+) batches=(\d+) completions=(\d+) ring=(\d+)$/m.exec(stderr.toString());
  if (!counters) throw new Error(`Missing unlink provider counters: ${stderr}`);
  const [wakeups, batches, completions, ring] = counters.slice(1).map(Number);
  return { wakeups: wakeups!, batches: batches!, completions: completions!, ring: ring! };
}

const samples = { default: [] as number[][], pool: [] as number[][] };
const counters = { default: [] as ReturnType<typeof providerStats>[], pool: [] as ReturnType<typeof providerStats>[] };
let operationCount = 0;
try {
  await execute([resolve(values.tsllvm!), "build", source, "-O2", "-o", executable]);
  const measured = { ...nodeEnv, TSLLVM_BENCH_UNLINK: "1", TSLLVM_IO_STATS: undefined };
  operationCount = workload((await execute([process.execPath, source], measured)).stdout).operationCount;

  async function sample(mode: Mode, collectStats: boolean) {
    const env = {
      ...measured,
      TSLLVM_IO_URING: mode === "pool" ? "off" : undefined,
      TSLLVM_IO_STATS: collectStats ? "1" : undefined,
    };
    const { stdout, stderr } = await execute([executable], env);
    const { operationCount: removed, latencies } = workload(stdout);
    if (removed !== operationCount) throw new Error(`${mode}: removed ${removed} files, expected ${operationCount}`);
    if (collectStats) {
      const result = providerStats(stderr);
      if (!result.wakeups || !result.batches || result.completions < operationCount ||
          result.ring > operationCount || (mode === "pool" && result.ring))
        throw new Error(`${mode}: inconsistent provider counters: ${stderr}`);
      counters[mode].push(result);
    } else {
      samples[mode].push(latencies);
    }
  }
  for (let i = 0; i < runs; ++i) {
    const order = i % 2 ? ["pool", "default"] as const : modes;
    for (const mode of order) await sample(mode, false);
    for (const mode of order) await sample(mode, true);
  }
} finally {
  rmSync(work, { recursive: true, force: true });
}

function percentile(sorted: number[], rank: number) {
  return sorted[Math.ceil(sorted.length * rank) - 1]! / 1_000;
}

const results = modes.map((mode) => {
  const observations = samples[mode].flat().toSorted((a, b) => a - b);
  let wakeups = 0, batches = 0, completions = 0, ring = 0;
  for (const row of counters[mode]) {
    wakeups += row.wakeups;
    batches += row.batches;
    completions += row.completions;
    ring += row.ring;
  }
  return {
    mode, wakeups, batches, completions, ring,
    p95Us: percentile(observations, 0.95),
    p99Us: percentile(observations, 0.99),
    samplesNs: samples[mode], providerSamples: counters[mode],
  };
});
const host = { kernel: release(), arch: arch(), cpu: cpus()[0]?.model };
const report = { host, revision: process.env.GITHUB_SHA, runs, operationCount, results };
const markdown = [
  "## Native unlink providers",
  "",
  `${runs} fresh Linux processes per mode at -O2 on ${host.arch} (${host.cpu}, kernel ${host.kernel}). Each removes ${operationCount} files in bursts of 40 and verifies removal. Latency is measured from submission through the Promise reaction and includes first-use setup. The same binary ran in both modes. Provider counts come from separate repetitions with tracing enabled.`,
  "",
  "| Provider selection | Successful ring operations | Wakeups harvested | Nonempty batches | Completions per batch | p95 (µs) | p99 (µs) |",
  "| --- | ---: | ---: | ---: | ---: | ---: | ---: |",
  ...results.map(({ mode, ring, wakeups, batches, completions, p95Us, p99Us }) =>
    `| ${mode} | ${ring} | ${wakeups} | ${batches} | ${(completions / batches).toFixed(2)} | ${p95Us.toFixed(1)} | ${p99Us.toFixed(1)} |`),
  ...(results[0]!.ring === 0 ? ["", "The default selection fell back to the pool on this runner."] : []),
  "",
].join("\n");
mkdirSync(out, { recursive: true });
writeFileSync(join(out, "bench-io.md"), markdown);
writeFileSync(join(out, "bench-io.json"), JSON.stringify(report, null, 2) + "\n");
process.stdout.write(markdown);
