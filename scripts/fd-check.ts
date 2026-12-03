import { mkdtempSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { ROOT, run } from "./lib.ts";

const compiler = process.argv[2] ?? join(ROOT, "target/ci/tsllvm");
const fixture = join(ROOT, "tests/e2e/heap/_fd-count/main.mjs");
const expected = "idle: descriptor count returned to baseline\nexit: descriptor count returned to baseline\n";
const work = mkdtempSync(join(tmpdir(), "tsllvm-fd-check-"));
try {
  const oracle = await run([process.execPath, fixture], { cwd: work, timeoutMs: 30_000 });
  if (oracle.code !== 0 || oracle.stdout.toString() !== expected) {
    throw new Error(`Node descriptor probe failed\n${oracle.stdout}${oracle.stderr}`);
  }
  for (const encoding of ["nanbox", "jsc"]) {
    const executable = join(work, encoding);
    const build = await run([compiler, "build", fixture, "-O2", "-C", `value-encoding=${encoding}`, "-o", executable], {
      timeoutMs: 30_000,
    });
    if (build.code !== 0) throw new Error(`${encoding} build failed\n${build.stderr}`);
    const clean = await run([executable], { cwd: work, timeoutMs: 30_000 });
    if (clean.code !== 0 || !clean.stdout.equals(oracle.stdout)) {
      throw new Error(`${encoding} descriptor probe failed\n${clean.stdout}${clean.stderr}`);
    }
    const leaked = await run([executable, "leak"], { cwd: work, timeoutMs: 30_000 });
    const diagnostic = leaked.stderr.toString();
    if (leaked.code !== 1 || !/^idle: unexpectedly open descriptors \d+$/m.test(diagnostic) ||
        !/^exit: unexpectedly open descriptors \d+$/m.test(diagnostic)) {
      throw new Error(`${encoding} failed to detect the deliberately open descriptor\n${leaked.stdout}${diagnostic}`);
    }
    console.log(`${encoding} ${expected.trimEnd()}`);
  }
} finally {
  rmSync(work, { recursive: true, force: true });
}
