// Measure front-end lowering for two pinned npm package inputs on Linux.
import { mkdir, mkdtemp, readFile, rename, rm, stat, writeFile } from "node:fs/promises";
import { join, resolve } from "node:path";
import { parseArgs } from "node:util";
import { takeCompileTimings } from "./test262-exec-case.ts";
import { checkDigest, fetchPinned, ROOT, run, which } from "./lib.ts";

const packages = [
  {
    name: "@babel/parser@7.28.5",
    url: "https://registry.npmjs.org/@babel/parser/-/parser-7.28.5.tgz",
    digest: "d69b0c78b14cfef7d9ac3e933473839ba61080fdc8c9f0a787ac8bf0ea18bea7",
    entry: "package/lib/index.js",
  },
  {
    name: "typescript@5.9.3",
    url: "https://registry.npmjs.org/typescript/-/typescript-5.9.3.tgz",
    digest: "10e108c9cf7d5f2879053dff18515fb405abf2ccef63eaaf017d9c571687a1d3",
    entry: "package/lib/_tsc.js",
  },
];

const { values } = parseArgs({
  options: {
    tsllvm: { type: "string", default: join(ROOT, "target/ci/tsllvm") },
    "work-dir": { type: "string", default: join(ROOT, ".cache/frontend-profile") },
    "timeout-seconds": { type: "string", default: "60" },
  },
});
const compiler = resolve(values.tsllvm!);
const workDir = resolve(values["work-dir"]!);
const seconds = Number(values["timeout-seconds"]);
if (!Number.isSafeInteger(seconds) || seconds < 1) throw new Error("--timeout-seconds requires a positive integer");
const gnuTime = which("time");
if (!gnuTime) throw new Error("GNU time is required");

async function stage(source: typeof packages[number], work: string) {
  const archive = join(workDir, `${source.digest}.tgz`);
  const cached = await readFile(archive).catch((error: NodeJS.ErrnoException) => {
    if (error.code !== "ENOENT") throw error;
  });
  if (cached) {
    checkDigest(cached, source.digest, archive);
  } else {
    const download = join(work, "download.tgz");
    await writeFile(download, await fetchPinned(source.url, source.digest));
    await rename(download, archive);
  }
  const unpacked = await run(["tar", "-xzf", archive, "package/package.json", source.entry], { cwd: work });
  if (unpacked.code !== 0) throw new Error(unpacked.stderr.toString());
  return join(work, source.entry);
}

async function profile(source: typeof packages[number]) {
  const work = await mkdtemp(join(workDir, "probe-"));
  try {
    const input = await stage(source, work);
    const time = join(work, "time");
    const outcome = await run([
      gnuTime!, "-q", "-o", time, "-f", "%e %M",
      "timeout", "--kill-after=1s", `${seconds}s`,
      compiler, "build", input, "--emit=dyn", "--time-phases", "-o", join(work, "program.mlir"),
    ], {
      cwd: work,
      env: { ...process.env, LC_ALL: "C", TMPDIR: work, TSLLVM_PROFILE_FRONTEND: "1" },
      maxOutputBytes: 64 * 1024,
    });
    const [wallSeconds, peakRssKiB] = (await readFile(time, "utf8")).trim().split(" ").map(Number);
    const phasesNs = takeCompileTimings(outcome);
    const stderr = outcome.stderr.toString();
    const counterPattern = /^tsllvm-error-flow: (\{[^\n]*\})\r?\n/gm;
    const errorFlow = Array.from(stderr.matchAll(counterPattern), ([, record]) => JSON.parse(record!));
    return {
      package: source.name,
      input: source.entry,
      inputBytes: (await stat(input)).size,
      status: outcome.code,
      signal: outcome.signal,
      timedOut: outcome.code === 124,
      wallSeconds,
      peakRssKiB,
      phasesNs,
      errorFlow,
      diagnosticsTruncated: outcome.truncated,
      diagnostics: stderr.replace(counterPattern, "").replaceAll(work + "/", "").trim(),
    };
  } finally {
    await rm(work, { recursive: true, force: true });
  }
}

await mkdir(workDir, { recursive: true });
const results = [];
for (const source of packages) results.push(await profile(source));
console.log(JSON.stringify({ compiler, seconds, results }, null, 2));
