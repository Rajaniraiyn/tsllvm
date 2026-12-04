#!/usr/bin/env node
// Differential tests: compile each tests/e2e program with tsllvm and compare
// against Node.js (the conformance oracle). Stdout must match byte for byte,
// exit status must match, and when Node dies of an uncaught error tsllvm must
// report the same error class. Fixtures with a compare-stderr header also
// compare raw stderr. A timeout on either side is a failure.
//
// usage: node scripts/difftest.ts [--shard I/N] [--opt N] [--hints off|on|lie|lie:<family>|all] [--value-encoding nanbox|jsc] [--tsllvm PATH] [--node PATH] [FILE...]

import { copyFileSync, mkdirSync, mkdtempSync, readFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join, relative, resolve } from "node:path";
import { parseArgs } from "node:util";
import { compare, describeOutputDifference, firstDifferingRecord, nodeEnv } from "./differential.ts";
import { fixtureEntries } from "./e2e-fixtures.ts";
import { CPUS, ROOT, parseShard, pool, run, testRuntimeLink, type Outcome } from "./lib.ts";

const { values: opts, positionals } = parseArgs({
  allowPositionals: true,
  options: {
    shard: { type: "string", default: "1/1" },
    opt: { type: "string", default: "2" },
    hints: { type: "string", default: "off" },
    "value-encoding": { type: "string" },
    "check-llvm-facts": { type: "boolean" },
    "intl-locales": { type: "string" },
    tsllvm: { type: "string", default: join(ROOT, "target/ci/tsllvm") },
    node: { type: "string", default: "node" },
    timeout: { type: "string", default: "30" },
  },
});
if (!/^(?:off|on|lie(?::\w+)?|all)$/.test(opts.hints!))
  throw new Error("--hints must be off, on, lie, lie:<family>, or all");
const hintModes = opts.hints === "all" ? ["off", "on", "lie"] : [opts.hints!];
const encoding = opts["value-encoding"];
const codegen = encoding === undefined ? [] : ["-C", `value-encoding=${encoding}`];
if (opts["check-llvm-facts"]) codegen.push("-C", "llvm-facts=check");
if (opts["intl-locales"] !== undefined) codegen.push("-C", `intl-locales=${opts["intl-locales"]}`);
const timeoutMs = Number(opts.timeout) * 1000;

async function buildFixtureLibrary(source: string, name: string, directory: string) {
  mkdirSync(directory);
  const object = join(directory, `${name}.o`);
  const shared = join(directory, `lib${name}.so`);
  const archive = join(directory, `lib${name}.a`);
  for (const command of [
    ["cc", "-fPIC", "-c", source, "-o", object],
    ["cc", "-shared", object, "-o", shared],
    ["ar", "rcs", archive, object],
  ]) {
    // The per-case timeout bounds one program run. These commands have stalled past
    // it on loaded CI runners (#936), so they get their own budget and one retry.
    let built = await run(command, { timeoutMs: 60_000 });
    if (built.timedOut) built = await run(command, { timeoutMs: 60_000 });
    if (built.code !== 0) {
      const reason = built.timedOut ? "timed out" : built.signal ?? `exit ${built.code}`;
      return `FFI fixture library build failed (${reason}):\n  $ ${command.join(" ")}\n${built.stderr}`;
    }
  }
  return { shared, archive };
}

const [shard, shards] = parseShard(opts.shard!, "--shard");
const entriesToRun = positionals.length
  ? positionals.flatMap((file) => fixtureEntries(resolve(file)))
  : fixtureEntries(join(ROOT, "tests/e2e"), true)
    .filter((file) => process.env.TSLLVM_INTL_PROVIDER !== undefined ||
      !file.startsWith(join(ROOT, "tests/e2e/intl/with-provider") + "/"));
const files = entriesToRun.filter((_, i) => i % shards === shard - 1);
if (!files.length) throw new Error("difftest: no tests found");

const work = mkdtempSync(join(tmpdir(), "tsllvm-difftest-"));
const t0 = performance.now();
const fixtures = files.map((file) => {
  const fixture = readFileSync(file, "utf8");
  const name = /^\/\/ difftest: ffi-library ([A-Za-z0-9_-]+)\r?$/m.exec(fixture)?.[1];
  const library = name ? { name, source: join(dirname(file), `${name}.c`) } : undefined;
  return { file, fixture, library };
});
// Build each native fixture before starting the parallel compiler work.
const libraries = new Map<string, Awaited<ReturnType<typeof buildFixtureLibrary>>>();
for (const { library } of fixtures) {
  if (library && !libraries.has(library.source)) {
    const directory = join(work, `ffi-${libraries.size}`);
    libraries.set(library.source, await buildFixtureLibrary(library.source, library.name, directory));
  }
}
if (libraries.size) console.log(`FFI fixture library build attempts ${libraries.size}`);
const cases = fixtures.flatMap((fixture) => hintModes.map((hints) => ({ ...fixture, hints })));
const runtimeLink = testRuntimeLink();
const sanitizeRuntime = process.env.TSLLVM_RUNTIME_ASAN === "1";
const results = await pool(cases, CPUS, async ({ file, fixture, library, hints }, i) => {
  const test262Host = /^\/\/ difftest: test262-host\r?$/m.test(fixture);
  const script = /^\/\/ difftest: script\r?$/m.test(fixture);
  const buildFlags = test262Host ? ["--test262-host"] : [];
  if (script) buildFlags.push("--script");
  const executables = [{ name: "dlopen", args: [] as string[], path: join(work, `${i}.out`) }];
  let cwd: string | undefined;
  if (library) {
    const prepared = libraries.get(library.source)!;
    if (typeof prepared === "string") return prepared;
    cwd = join(work, String(i));
    mkdirSync(cwd);
    const shared = join(cwd, `lib${library.name}.so`);
    const archive = join(cwd, `lib${library.name}.a`);
    copyFileSync(prepared.shared, shared);
    copyFileSync(prepared.archive, archive);
    const binding = ["--ffi-link", `./lib${library.name}.so`];
    executables.push(
      { name: "linked shared library", args: [...binding, "--link-arg", shared], path: join(cwd, "shared.out") },
      { name: "linked archive", args: [...binding, "--link-arg", archive], path: join(cwd, "static.out") },
    );
  }
  for (const { name, args, path } of executables) {
    const built = await run([opts.tsllvm!, "build", file, "-o", path, `-O${opts.opt}`, ...codegen, ...buildFlags, ...args], {
      timeoutMs: 180_000,
      env: { ...process.env, TSLLVM_HINTS: hints, TSLLVM_RUNTIME_LINK: args.length ? "bitcode" : runtimeLink },
    });
    if (built.code !== 0) return `${name} compile failed:\n${built.stderr}`;
  }
  const seed = /^\/\/ difftest: random-seed (-?\d+)\r?$/m.exec(fixture)?.[1];
  const nodeFlags = seed === undefined ? [] : [`--random-seed=${seed}`];
  if (test262Host) nodeFlags.push("--unhandled-rejections=none", "--import", join(ROOT, "tests/e2e/test262-host/_oracle/host.mjs"));
  if (/^\/\/ difftest: disallow-string-codegen\r?$/m.test(fixture)) nodeFlags.push("--disallow-code-generation-from-strings");
  const nodeInput = script ? ["--input-type=commonjs", "-e", fixture] : [file];
  const zones = /^\/\/ difftest: tz ([A-Za-z0-9_+/: -]+)\r?$/m.exec(fixture)?.[1]?.split(/ +/) ?? [undefined];
  const locales = /^\/\/ difftest: locale ([A-Za-z0-9_.@+ -]+)\r?$/m.exec(fixture)?.[1]?.trim().split(/ +/) ?? [undefined];
  const compareStderr = /^\/\/ difftest: compare-stderr\r?\n/.test(fixture);
  const compareMergedOutput = /^\/\/ difftest: compare-merged-output\r?$/m.test(fixture);
  const stdoutGate = /^\/\/ difftest: stdout-gate\r?$/m.test(fixture)
    ? "difftest: release stdout\n"
    : undefined;
  const namedPipe = /^\/\/ difftest: named-pipe\r?$/m.test(fixture);
  // Merge descriptors in the child so ordering is captured before Node reads the pipe.
  const executionCommand = (args: string[]) => compareMergedOutput
    ? ["bash", "-c", 'exec "$@" 2>&1', "difftest", ...args]
    : args;
  const consoleEnv = compareMergedOutput ? { NODE_NO_WARNINGS: undefined, FORCE_COLOR: undefined, NO_COLOR: "1" } : {};
  const normalizeOutput = (output: Outcome) => compareMergedOutput
    ? { ...output, stdout: Buffer.from(output.stdout.toString("latin1").replace(/\(node:\d+\)(?= Warning:)/g, "(node:PID)"), "latin1") }
    : output;
  const failures: string[] = [];
  const ioUring = /^\/\/ difftest: io-uring-fallback\r?$/m.test(fixture) ? [undefined, "off"] : [undefined];
  const hosts = locales.flatMap((locale) => zones.flatMap((zone) => ioUring.map((ring) => ({
    ...(locale === undefined ? {} : { LC_ALL: locale }),
    ...(zone === undefined ? {} : { TZ: zone }),
    ...(ring === undefined ? {} : { TSLLVM_IO_URING: ring }),
  }))));
  const runFixture = async (args: string[], env: NodeJS.ProcessEnv, id: string) => {
    let directory = cwd;
    if (namedPipe) {
      directory = join(work, id);
      mkdirSync(directory);
      const created = await run(["mkfifo", "input"], { cwd: directory, timeoutMs });
      if (created.code !== 0) throw new Error(`mkfifo input failed: ${created.stderr}`);
    }
    return run(executionCommand(args), { cwd: directory, timeoutMs, env, stdoutGate });
  };
  for (const [hostIndex, host] of hosts.entries()) {
    const env = {
      ...process.env,
      ...consoleEnv,
      ...host,
      ...(seed === undefined ? {} : { TSLLVM_RANDOM_SEED: seed }),
    };
    const [want, ...outputs] = await Promise.all([
      runFixture([opts.node!, ...nodeFlags, ...nodeInput], { ...nodeEnv, ...consoleEnv, ...host }, `${i}-${hostIndex}-node`),
      ...executables.map(({ path }, index) => runFixture([path], env, `${i}-${hostIndex}-${index}`)),
    ]);
    for (const [index, got] of outputs.entries()) {
      const { name } = executables[index]!;
      // Some fixtures expect a nonzero exit. Reject sanitizer diagnostics
      // independently of whether that exit matches the oracle.
      if (sanitizeRuntime && /(?:ERROR|SUMMARY): (?:AddressSanitizer|LeakSanitizer|UndefinedBehaviorSanitizer)|AddressSanitizer:DEADLYSIGNAL/.test(got.stderr.toString())) {
        failures.push(`${name} sanitizer report:\n${got.stderr}`);
        continue;
      }
      const msg: string[] = [];
      const { node, native, interrupted, stdout } = compare(normalizeOutput(want), normalizeOutput(got));
      // Exact stderr comparison already checks the diagnostic and its error class.
      const terminationDiffers = compareStderr ? want.code !== got.code : node !== native;
      if (interrupted || terminationDiffers) msg.push(`termination: node=${node} tsllvm=${native}`);
      if (stdout) msg.push(describeOutputDifference("stdout", stdout));
      const stderr = compareStderr ? firstDifferingRecord(want.stderr, got.stderr) : undefined;
      if (stderr) msg.push(describeOutputDifference("stderr", stderr));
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
