#!/usr/bin/env bun
// Differential tests: compile each tests/e2e program with tsllvm and compare
// against Node.js (the conformance oracle). Stdout must match byte for byte,
// exit status must match, and when Node dies of an uncaught error tsllvm must
// report the same error class. A timeout on either side is a failure.
//
// usage: bun scripts/difftest.ts [--opt N] [--tsllvm PATH] [--node PATH] [FILE...]

import { mkdtempSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, relative } from "node:path";
import { parseArgs } from "node:util";
import { CPUS, ROOT, decode, pool, run, type Outcome } from "./lib.ts";

const { values: opts, positionals } = parseArgs({
  allowPositionals: true,
  options: {
    opt: { type: "string", default: "2" },
    tsllvm: { type: "string", default: join(ROOT, "target/ci/tsllvm") },
    node: { type: "string", default: "node" },
    timeout: { type: "string", default: "30" },
  },
});
const timeoutMs = Number(opts.timeout) * 1000;

const files = positionals.length
  ? positionals.map((f) => join(process.cwd(), f))
  : [...new Bun.Glob("tests/e2e/**/*.{js,ts}").scanSync({ cwd: ROOT, absolute: true })].sort();
if (!files.length) throw new Error("difftest: no tests found");

const errorClass = (o: Outcome) => /\b([A-Z][A-Za-z]*Error):/.exec(decode(o.stderr))?.[1];
const nodeEnv = { ...process.env, NO_COLOR: "1", NODE_OPTIONS: undefined, FORCE_COLOR: undefined };

function lineDiff(want: string, got: string): string {
  const w = want.split("\n");
  const g = got.split("\n");
  let i = 0;
  while (i < w.length && i < g.length && w[i] === g[i]) i++;
  const show = (tag: string, ls: string[]) =>
    ls.slice(Math.max(0, i - 1), i + 3).map((l) => `  ${tag} ${JSON.stringify(l)}`).join("\n");
  return `stdout differs at line ${i + 1}:\n${show("- node  ", w)}\n${show("+ tsllvm", g)}`;
}

const work = mkdtempSync(join(tmpdir(), "tsllvm-difftest-"));
const t0 = performance.now();
const results = await pool(files, CPUS, async (file, i) => {
  const exe = join(work, `${i}.out`);
  const built = await run([opts.tsllvm!, "build", file, "-o", exe, `-O${opts.opt}`], { timeoutMs: 180_000 });
  if (built.code !== 0) return `compile failed:\n${decode(built.stderr)}`;
  const [want, got] = await Promise.all([
    run([opts.node!, file], { timeoutMs, env: nodeEnv }),
    run([exe], { timeoutMs }),
  ]);
  const msg: string[] = [];
  if (want.timedOut || got.timedOut) msg.push(`timeout: node=${want.timedOut} tsllvm=${got.timedOut}`);
  if (want.code !== got.code) msg.push(`exit status: node=${want.code} tsllvm=${got.code}`);
  if (!Buffer.from(want.stdout).equals(Buffer.from(got.stdout)))
    msg.push(lineDiff(decode(want.stdout), decode(got.stdout)));
  if (want.code !== 0 && errorClass(want) !== errorClass(got))
    msg.push(`error class: node=${errorClass(want)} tsllvm=${errorClass(got)}`);
  if (msg.length && got.stderr.length) msg.push(`tsllvm stderr:\n${decode(got.stderr).slice(-2000)}`);
  return msg.length ? msg.join("\n") : null;
});

const failed = results.flatMap((m, i) => (m ? [[relative(ROOT, files[i]!), m] as const] : []));
for (const [name, msg] of failed) console.log(`FAIL ${name}\n${msg}\n`);
console.log(
  `difftest [-O${opts.opt}]: ${files.length - failed.length}/${files.length} passed in ${((performance.now() - t0) / 1000).toFixed(1)}s`,
);
if (failed.length) {
  console.log(`executables kept in ${work}`);
  process.exit(1);
}
rmSync(work, { recursive: true, force: true });
