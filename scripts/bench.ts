#!/usr/bin/env node
// Measure startup-inclusive wall time in fresh processes, one at a time.
// usage: node scripts/bench.ts [--runs N] [--tsllvm PATH]

import { globSync, mkdirSync, mkdtempSync, rmSync, statSync, writeFileSync } from "node:fs";
import { arch, cpus, platform, release, tmpdir } from "node:os";
import { basename, join, resolve } from "node:path";
import { parseArgs } from "node:util";
import { ROOT, run } from "./lib.ts";

const { values: opts } = parseArgs({
  options: {
    runs: { type: "string", default: "11" },
    tsllvm: { type: "string", default: join(ROOT, "target/ci/tsllvm") },
  },
});
const runs = Number(opts.runs);
if (!Number.isSafeInteger(runs) || runs < 1) throw new Error("--runs must be a positive integer");
const compiler = resolve(opts.tsllvm!);
const files = globSync("bench/*.js", { cwd: ROOT }).sort();
if (!files.length) throw new Error("no benchmarks found in bench/");

const encodings = ["nanbox", "jsc"] as const;
const modes = [...encodings, "node", "node --jitless"] as const;
const env = { ...process.env, NO_COLOR: "1", NODE_OPTIONS: undefined, FORCE_COLOR: undefined };

async function measure(command: string[], timeoutMs: number) {
  const start = performance.now();
  const result = await run(command, { timeoutMs, env });
  const ms = performance.now() - start;
  if (result.timedOut || result.code !== 0)
    throw new Error(`${command.join(" ")}: ${result.timedOut ? "timed out" : `exit status ${result.code}`}\n${result.stderr}`);
  return { ms, stdout: result.stdout };
}

function stats(samplesMs: number[]) {
  const sorted = samplesMs.toSorted((a, b) => a - b);
  const mid = Math.floor(sorted.length / 2);
  const medianMs = sorted.length % 2 ? sorted[mid]! : (sorted[mid - 1]! + sorted[mid]!) / 2;
  const mean = samplesMs.reduce((sum, ms) => sum + ms, 0) / samplesMs.length;
  const stddevMs = Math.sqrt(samplesMs.reduce((sum, ms) => sum + (ms - mean) ** 2, 0) / samplesMs.length);
  return { medianMs, minMs: sorted[0]!, stddevMs, samplesMs };
}

const work = mkdtempSync(join(tmpdir(), "tsllvm-bench-"));
async function benchmark(file: string, index: number) {
  const source = join(ROOT, file);
  const node = [process.execPath, source];
  const { stdout: expected } = await measure(node, 30_000);
  if (!expected.length) throw new Error(`${file}: Node produced no checksum`);

  const builds = [];
  // Alternate build order across workloads to balance startup and cache effects.
  for (const encoding of index % 2 ? encodings.toReversed() : encodings) {
    const exe = join(work, `${encoding}.out`);
    const { ms: compileMs } = await measure(
      [compiler, "build", source, "-o", exe, "-O2", "-C", `value-encoding=${encoding}`],
      180_000,
    );
    builds.push({ encoding, compileMs, binaryBytes: statSync(exe).size });
  }

  const commands = {
    nanbox: [join(work, "nanbox.out")],
    jsc: [join(work, "jsc.out")],
    node,
    "node --jitless": [process.execPath, "--jitless", source],
  };
  const samples: Record<(typeof modes)[number], number[]> = {
    nanbox: [],
    jsc: [],
    node: [],
    "node --jitless": [],
  };
  async function checkedSample(mode: (typeof modes)[number]) {
    const { ms, stdout } = await measure(commands[mode], 30_000);
    if (!stdout.equals(expected))
      throw new Error(`${file} (${mode}): expected ${JSON.stringify(expected.toString())}, got ${JSON.stringify(stdout.toString())}`);
    return ms;
  }

  for (const mode of modes) await checkedSample(mode);
  for (let sample = 0; sample < runs; sample++) {
    // Rotate order to spread drift across engines. No timed processes overlap.
    for (let i = 0; i < modes.length; i++) {
      const mode = modes[(index + sample + i) % modes.length]!;
      samples[mode].push(await checkedSample(mode));
    }
  }
  return {
    name: basename(file, ".js"),
    checksum: expected.toString(),
    builds,
    timings: modes.map((mode) => ({ mode, ...stats(samples[mode]) })),
  };
}

const results = [];
try {
  for (const [index, file] of files.entries()) results.push(await benchmark(file, index));
} finally {
  rmSync(work, { recursive: true, force: true });
}

const host = { platform: platform(), release: release(), arch: arch(), cpu: cpus()[0]?.model };
const report = { runs, node: process.version, host, revision: process.env.GITHUB_SHA, optimization: "O2", results };
const fmt = (ms: number) => ms.toFixed(2);
const markdown = [
  `${runs} fresh processes per mode on ${host.platform}/${host.arch} (${host.cpu}), Node ${report.node}, tsllvm -O2.`,
  "Run times are median / min / population standard deviation in ms and include startup. Builds are single samples.",
  "",
  "| Benchmark | NaN-box (ms) | JSC (ms) | Node (ms) | Node jitless (ms) | NaN-box build (ms / bytes) | JSC build (ms / bytes) |",
  "| --- | ---: | ---: | ---: | ---: | ---: | ---: |",
  ...results.map(({ name, timings, builds }) => {
    const times = timings.map(({ medianMs, minMs, stddevMs }) => [medianMs, minMs, stddevMs].map(fmt).join(" / "));
    const sizes = encodings.map((encoding) => {
      const build = builds.find((b) => b.encoding === encoding)!;
      return `${fmt(build.compileMs)} / ${build.binaryBytes}`;
    });
    return `| ${[name, ...times, ...sizes].join(" | ")} |`;
  }),
].join("\n") + "\n";

const out = join(ROOT, "out");
mkdirSync(out, { recursive: true });
writeFileSync(join(out, "bench.md"), markdown);
writeFileSync(join(out, "bench.json"), JSON.stringify(report, null, 2) + "\n");
process.stdout.write(markdown);
