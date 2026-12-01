#!/usr/bin/env node
// Differential tests: compile each tests/e2e program with tsllvm and compare
// against Node.js (the conformance oracle). Stdout must match byte for byte,
// exit status must match, and when Node dies of an uncaught error tsllvm must
// report the same error class. Fixtures with a compare-stderr header also
// compare raw stderr. A timeout on either side is a failure.
//
// usage: node scripts/difftest.ts [--shard I/N] [--opt N] [--hints off|on|lie|all] [--value-encoding nanbox|jsc] [--tsllvm PATH] [--node PATH] [FILE...]

import { mkdirSync, mkdtempSync, readFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join, relative, resolve } from "node:path";
import { parseArgs } from "node:util";
import { compare, nodeEnv } from "./differential.ts";
import { fixtureEntries } from "./e2e-fixtures.ts";
import { CPUS, ROOT, parseShard, pool, run, testRuntimeLink } from "./lib.ts";

const { values: opts, positionals } = parseArgs({
  allowPositionals: true,
  options: {
    shard: { type: "string", default: "1/1" },
    opt: { type: "string", default: "2" },
    hints: { type: "string", default: "off" },
    "value-encoding": { type: "string" },
    "intl-locales": { type: "string" },
    tsllvm: { type: "string", default: join(ROOT, "target/ci/tsllvm") },
    node: { type: "string", default: "node" },
    timeout: { type: "string", default: "30" },
  },
});
if (!["off", "on", "lie", "all"].includes(opts.hints!))
  throw new Error("--hints must be off, on, lie, or all");
const hintModes = opts.hints === "all" ? ["off", "on", "lie"] : [opts.hints!];
const encoding = opts["value-encoding"];
const codegen = encoding === undefined ? [] : ["-C", `value-encoding=${encoding}`];
if (opts["intl-locales"] !== undefined) codegen.push("-C", `intl-locales=${opts["intl-locales"]}`);
const timeoutMs = Number(opts.timeout) * 1000;

const [shard, shards] = parseShard(opts.shard!, "--shard");
const entriesToRun = positionals.length
  ? positionals.flatMap((file) => fixtureEntries(resolve(file)))
  : fixtureEntries(join(ROOT, "tests/e2e"), true)
    .filter((file) => process.env.TSLLVM_INTL_PROVIDER !== undefined ||
      !file.startsWith(join(ROOT, "tests/e2e/intl/with-provider") + "/"));
const files = entriesToRun.filter((_, i) => i % shards === shard - 1);
if (!files.length) throw new Error("difftest: no tests found");

function lineDiff(stream: "stdout" | "stderr", want: string, got: string): string {
  const w = want.split("\n");
  const g = got.split("\n");
  let i = 0;
  while (i < w.length && i < g.length && w[i] === g[i]) i++;
  const show = (tag: string, ls: string[]) =>
    ls.slice(Math.max(0, i - 1), i + 3).map((l) => `  ${tag} ${JSON.stringify(l)}`).join("\n");
  return `${stream} differs at line ${i + 1}:\n${show("- node  ", w)}\n${show("+ tsllvm", g)}`;
}

const work = mkdtempSync(join(tmpdir(), "tsllvm-difftest-"));
const t0 = performance.now();
const cases = files.flatMap((file) => hintModes.map((hints) => ({ file, hints })));
const runtimeLink = testRuntimeLink();
const results = await pool(cases, CPUS, async ({ file, hints }, i) => {
  const fixture = readFileSync(file, "utf8");
  const library = /^\/\/ difftest: ffi-library ([A-Za-z0-9_-]+)\r?$/m.exec(fixture)?.[1];
  const test262Host = /^\/\/ difftest: test262-host\r?$/m.test(fixture);
  const hostFlags = test262Host ? ["--test262-host"] : [];
  const executables = [{ name: "dlopen", args: [] as string[], path: join(work, `${i}.out`) }];
  let cwd: string | undefined;
  if (library) {
    cwd = join(work, String(i));
    mkdirSync(cwd);
    const object = join(cwd, `${library}.o`);
    const shared = join(cwd, `lib${library}.so`);
    const archive = join(cwd, `lib${library}.a`);
    for (const command of [
      ["cc", "-fPIC", "-c", join(dirname(file), `${library}.c`), "-o", object],
      ["cc", "-shared", object, "-o", shared],
      ["ar", "rcs", archive, object],
    ]) {
      const built = await run(command, { timeoutMs });
      if (built.code !== 0) return `FFI fixture library build failed:\n${built.stderr}`;
    }
    const binding = ["--ffi-link", `./lib${library}.so`];
    executables.push(
      { name: "linked shared library", args: [...binding, "--link-arg", shared], path: join(cwd, "shared.out") },
      { name: "linked archive", args: [...binding, "--link-arg", archive], path: join(cwd, "static.out") },
    );
  }
  for (const { name, args, path } of executables) {
    const built = await run([opts.tsllvm!, "build", file, "-o", path, `-O${opts.opt}`, ...codegen, ...hostFlags, ...args], {
      timeoutMs: 180_000,
      env: { ...process.env, TSLLVM_HINTS: hints, TSLLVM_RUNTIME_LINK: args.length ? "bitcode" : runtimeLink },
    });
    if (built.code !== 0) return `${name} compile failed:\n${built.stderr}`;
  }
  const seed = /^\/\/ difftest: random-seed (-?\d+)\r?$/m.exec(fixture)?.[1];
  const nodeFlags = seed === undefined ? [] : [`--random-seed=${seed}`];
  if (test262Host) nodeFlags.push("--unhandled-rejections=none", "--import", join(ROOT, "tests/e2e/test262-host/_oracle/host.mjs"));
  const zones = /^\/\/ difftest: tz ([A-Za-z0-9_+/: -]+)\r?$/m.exec(fixture)?.[1]?.split(/ +/) ?? [undefined];
  const locales = /^\/\/ difftest: locale ([A-Za-z0-9_.@+ -]+)\r?$/m.exec(fixture)?.[1]?.trim().split(/ +/) ?? [undefined];
  const compareStderr = /^\/\/ difftest: compare-stderr\r?\n/.test(fixture);
  const failures: string[] = [];
  const hosts = locales.flatMap((locale) => zones.map((zone) => ({
    ...(locale === undefined ? {} : { LC_ALL: locale }),
    ...(zone === undefined ? {} : { TZ: zone }),
  })));
  for (const host of hosts) {
    const env = {
      ...process.env,
      ...host,
      ...(seed === undefined ? {} : { TSLLVM_RANDOM_SEED: seed }),
    };
    const [want, ...outputs] = await Promise.all([
      run([opts.node!, ...nodeFlags, file], { cwd, timeoutMs, env: { ...nodeEnv, ...host } }),
      ...executables.map(({ path }) => run([path], { cwd, timeoutMs, env })),
    ]);
    for (const [index, got] of outputs.entries()) {
      const { name } = executables[index]!;
      const msg: string[] = [];
      const { node, native, interrupted, stdoutDiffers } = compare(want, got);
      if (interrupted || node !== native) msg.push(`termination: node=${node} tsllvm=${native}`);
      if (stdoutDiffers) msg.push(lineDiff("stdout", want.stdout.toString("utf8"), got.stdout.toString("utf8")));
      if (compareStderr && !want.stderr.equals(got.stderr))
        msg.push(lineDiff("stderr", want.stderr.toString("utf8"), got.stderr.toString("utf8")));
      if (msg.length && got.stderr.length) msg.push(`tsllvm stderr:\n${got.stderr.toString("utf8").slice(-2000)}`);
      if (msg.length) {
        const label = Object.entries(host).map(([key, value]) => `${key}=${value}`).join(" ");
        failures.push([library ? name : "", label, ...msg].filter(Boolean).join("\n"));
      }
    }
  }
  return failures.length ? failures.join("\n") : null;
});

const failed = results.flatMap((m, i) => (m ? [[`${relative(ROOT, cases[i]!.file)} [hints=${cases[i]!.hints}]`, m] as const] : []));
for (const [name, msg] of failed) console.log(`FAIL ${name}\n${msg}\n`);
console.log(
  `difftest [-O${opts.opt}, ${encoding ?? "default"}, hints=${opts.hints}]: ${cases.length - failed.length}/${cases.length} passed in ${((performance.now() - t0) / 1000).toFixed(1)}s`,
);
if (failed.length) {
  console.log(`executables kept in ${work}`);
  process.exit(1);
}
rmSync(work, { recursive: true, force: true });
