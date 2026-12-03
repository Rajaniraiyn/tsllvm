import { mkdir, mkdtemp, rm, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import { stage } from "./corpus.ts";
import { fetchSource } from "./corpus-fetch.ts";
import { programs } from "./corpus-manifest.ts";
import { nodeEnv } from "./differential.ts";
import { ROOT, run } from "./lib.ts";

function parseCensus(stderr: string) {
  const header = /^tsllvm census samples=(\d+) turns=(\d+) native_bytes=(\d+)$/m.exec(stderr);
  if (!header) throw new Error(`missing heap census\n${stderr}`);
  const pattern = /^tsllvm census site=(\d+) layout=(\d+) class=(\d+) count=(\d+) bytes=(\d+) live=(\d+) pending=(\d+) peak=(\d+) deaths=(\d+) same_turn=(\d+) after_turn=(\d+) name=(.+)$/gm;
  const sites = [...stderr.matchAll(pattern)].map((site) => {
    const [id, layout, placement, count, bytes, live, pending, peak, deaths, sameTurn, afterTurn] =
      site.slice(1, 12).map(Number);
    return { id: id!, layout, placement: placement!, count: count!, bytes: bytes!, live: live!,
      pending, peak, deaths, sameTurn: sameTurn!, afterTurn, name: site[12]! };
  });
  if (!sites.length) throw new Error("heap census contains no allocation sites");
  const edges = [...stderr.matchAll(/^tsllvm census edge=(\d+):(\d+)$/gm)]
    .map(([, source, target]) => [Number(source), Number(target)] as const);
  const outgoing = new Map<number, number[]>();
  const incoming = new Map<number, number[]>();
  for (const { id } of sites) {
    outgoing.set(id, []);
    incoming.set(id, []);
  }
  for (const [source, target] of edges) {
    outgoing.get(source)!.push(target);
    incoming.get(target)!.push(source);
  }
  const visited = new Set<number>();
  function visit(id: number, graph: Map<number, number[]>, order: number[]) {
    if (visited.has(id)) return;
    visited.add(id);
    for (const successor of graph.get(id)!) visit(successor, graph, order);
    order.push(id);
  }
  const order: number[] = [];
  for (const { id } of sites) visit(id, outgoing, order);
  visited.clear();
  const cyclic = new Set<number>();
  for (const id of order.reverse()) {
    const component: number[] = [];
    visit(id, incoming, component);
    if (component.length > 1 || outgoing.get(id)!.includes(id)) {
      for (const member of component) cyclic.add(member);
    }
  }
  if (sites.some(({ id, placement }) => cyclic.has(id) && placement < 7)) {
    throw new Error("observed heap edges contradict a classified allocation site");
  }
  return {
    samples: Number(header[1]), turns: Number(header[2]), nativeBytes: Number(header[3]),
    sites: sites.map((site) => ({ ...site, cyclic: cyclic.has(site.id) })), edges,
  };
}

const compiler = resolve(process.argv[2] ?? join(ROOT, "target/ci/tsllvm"));
const ids = ["octane-splay", "octane-richards", "octane-deltablue"];
const work = await mkdtemp(join(tmpdir(), "tsllvm-census-"));
const env = { ...nodeEnv, TSLLVM_HEAP_CENSUS: undefined, TSLLVM_RANDOM_SEED: "123" };
const results = [];
try {
  const vendor = await fetchSource("octane");
  for (const id of [...ids, "heap-escaping-control"]) {
    const dir = join(work, id);
    await mkdir(dir);
    const program = programs.find((program) => program.id === id);
    const source = program ? join(dir, program.entry) : join(ROOT, "bench/heap-escaping-control.js");
    if (program) await stage(program, dir, vendor);
    if (id === "octane-splay") {
      // The compatibility wrapper intentionally uses a tiny tree. Time the
      // upstream setup and one timed-benchmark iteration at their real sizes.
      await writeFile(source, Buffer.concat([
        vendor.get("base.js")!, Buffer.from("\n;\n"), vendor.get("splay.js")!,
        Buffer.from('\n;\nSplaySetup();\nSplayRun();\nSplayTearDown();\nconsole.log("Splay completed");\n'),
      ]));
    }
    const oracle = await run([process.execPath, source], { cwd: dir, env, timeoutMs: 30_000 });
    if (oracle.code !== 0) throw new Error(`${id}: Node failed\n${oracle.stderr}`);
    const readings = { normal: [] as number[], census: [] as number[] };
    for (const mode of ["normal", "census"] as const) {
      const build = await run([compiler, "build", source, "-O2", "-o", join(dir, mode)], {
        cwd: dir, timeoutMs: 120_000,
        env: { ...env, TSLLVM_HEAP_CENSUS: mode === "census" ? "1" : undefined },
      });
      if (build.code !== 0) throw new Error(`${id} ${mode}: build failed\n${build.stderr}`);
    }
    let census: ReturnType<typeof parseCensus> | undefined;
    for (let sample = 0; sample < 3; ++sample) {
      for (const mode of sample % 2 === 0 ? ["normal", "census"] as const : ["census", "normal"] as const) {
        const start = performance.now();
        const outcome = await run([join(dir, mode)], { cwd: dir, env, timeoutMs: 30_000 });
        readings[mode].push(performance.now() - start);
        if (outcome.code !== 0 || !outcome.stdout.equals(oracle.stdout)) {
          throw new Error(`${id} ${mode}: native result differs from Node\n${outcome.stdout}${outcome.stderr}`);
        }
        if (mode === "census") census = parseCensus(outcome.stderr.toString());
        else if (outcome.stderr.includes("tsllvm census")) throw new Error("census ran in the control build");
      }
    }
    const report = census!;
    const allocated = report.sites.reduce((total, site) => total + site.bytes, report.nativeBytes);
    const qualified = report.sites.reduce((total, site) => total + (site.placement < 7 ? site.bytes : 0), 0);
    const live = report.sites.reduce((total, site) => total + site.live, 0);
    const cyclic = report.sites.reduce((total, site) => total + (site.cyclic ? site.live : 0), 0);
    const sameTurn = report.sites.reduce((total, site) => total + site.sameTurn, 0);
    const count = report.sites.reduce((total, site) => total + site.count, 0);
    if (!program && cyclic === 0) throw new Error("escaping control did not report its cycle");
    const median = (samples: number[]) => samples.toSorted((a, b) => a - b)[1]!;
    const normalMs = median(readings.normal);
    const censusMs = median(readings.census);
    results.push({ id, allocated, qualified, live, cyclic, sameTurn, count, normalMs, censusMs, readings, report });
  }
} finally {
  await rm(work, { recursive: true, force: true });
}

const octane = results.filter(({ id }) => ids.includes(id));
const share = octane.reduce((total, result) => total + result.qualified, 0) /
  octane.reduce((total, result) => total + result.allocated, 0);
const summary = [
  "### Heap census",
  "",
  "| Workload | Allocations | Allocated bytes | Classes 1–6 bytes | Live bytes | Live bytes at cyclic sites | Swept before next checkpoint | Baseline ms | Census ms | Overhead |",
  "| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |",
  ...results.map(({ id, count, allocated, qualified, live, cyclic, sameTurn, normalMs, censusMs }) =>
    `| ${id} | ${count} | ${allocated} | ${qualified} | ${live} | ${cyclic} | ${sameTurn} | ${normalMs.toFixed(2)} | ${censusMs.toFixed(2)} | ${(censusMs / normalMs).toFixed(2)}× |`),
  "",
  `Classes 1–6 account for ${(share * 100).toFixed(2)}% of allocated bytes across the three Octane workloads. The half-of-allocated-bytes gate ${share >= 0.5 ? "passes" : "fails"}.`,
  "",
].join("\n");
const out = join(ROOT, "out");
await mkdir(out, { recursive: true });
await writeFile(join(out, "heap-census.md"), summary);
await writeFile(join(out, "heap-census.json"), JSON.stringify({ share, results }, null, 2) + "\n");
console.log(summary);
