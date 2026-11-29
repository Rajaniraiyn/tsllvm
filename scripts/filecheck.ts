#!/usr/bin/env bun
// A minimal lit: run every `// RUN:` line of crates/tsllvm-backend/tests/mlir/**/*.mlir
// through bash with pipefail, substituting %s, tsllvm-opt and FileCheck.
//
// usage: bun scripts/filecheck.ts [--opt PATH] [--filecheck PATH]

import { join, relative } from "node:path";
import { parseArgs } from "node:util";
import { CPUS, ROOT, decode, pool, run } from "./lib.ts";

const { values: opts } = parseArgs({
  options: {
    opt: { type: "string", default: join(ROOT, "target/ci/tsllvm-opt") },
    filecheck: { type: "string", default: Bun.which("FileCheck-23") ?? Bun.which("FileCheck") ?? "FileCheck" },
  },
});

const dir = join(ROOT, "crates/tsllvm-backend/tests/mlir");
const files = [...new Bun.Glob("**/*.mlir").scanSync({ cwd: dir, absolute: true })].sort();
if (!files.length) throw new Error("no .mlir tests found");
const runs = (
  await Promise.all(
    files.map(async (file) =>
      (await Bun.file(file).text())
        .split("\n")
        .flatMap((l) => /^\s*\/\/ RUN:(.*)$/.exec(l)?.[1] ?? [])
        .map((cmd) => ({
          file,
          cmd: cmd.replaceAll("%s", file).replaceAll("tsllvm-opt", opts.opt!).replaceAll("FileCheck", opts.filecheck!),
        })),
    ),
  )
).flat();

const failures = (
  await pool(runs, CPUS, async ({ file, cmd }) => {
    const out = await run(["bash", "-o", "pipefail", "-c", cmd]);
    return out.code === 0
      ? null
      : `FAIL ${relative(dir, file)}\n  $ ${cmd}\n${decode(out.stdout)}${decode(out.stderr)}`;
  })
).filter(Boolean);

for (const f of failures) console.log(f);
console.log(`filecheck: ${runs.length - failures.length}/${runs.length} RUN lines in ${files.length} files passed`);
if (failures.length) process.exit(1);
