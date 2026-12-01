#!/usr/bin/env node
// A minimal lit: run every `// RUN:` line of crates/tsllvm-backend/tests/mlir/**/*.mlir
// through bash with pipefail, substituting input paths and tool names.
//
// usage: node scripts/filecheck.ts [--opt PATH] [--compiler PATH] [--filecheck PATH]

import { globSync, readFileSync } from "node:fs";
import { delimiter, dirname, join, relative } from "node:path";
import { parseArgs } from "node:util";
import { CPUS, ROOT, pool, run, which } from "./lib.ts";

const { values: opts } = parseArgs({
  options: {
    compiler: { type: "string", default: join(ROOT, "target/ci/tsllvm") },
    opt: { type: "string", default: join(ROOT, "target/ci/tsllvm-opt") },
    filecheck: { type: "string", default: which("FileCheck-23", "FileCheck") ?? "FileCheck" },
  },
});

const dir = join(ROOT, "crates/tsllvm-backend/tests/mlir");
const files = globSync("**/*.mlir", { cwd: dir }).map((f) => join(dir, f)).sort();
if (!files.length) throw new Error("no .mlir tests found");
const quote = (value: string) => "'" + value.replaceAll("'", "'\"'\"'") + "'";
const env = {
  ...process.env,
  C_INCLUDE_PATH: [join(ROOT, "third_party/ryu"), process.env.C_INCLUDE_PATH]
    .filter(Boolean).join(delimiter),
};
const substitutions: Record<string, string> = {
  "%e2e": join(ROOT, "tests/e2e"),
  "%regexp-archive": join(dirname(opts.compiler!), "libtsllvm_regexp.a"),
  "%tsllvm": opts.compiler!,
  "tsllvm-opt": opts.opt!,
  FileCheck: opts.filecheck!,
};
const runs = (
  await Promise.all(
    files.map(async (file) =>
      readFileSync(file, "utf8")
        .split("\n")
        .flatMap((l) => /^\s*\/\/ RUN:(.*)$/.exec(l)?.[1] ?? [])
        .map((cmd) => ({
          file,
          cmd: cmd.replace(/%s|%e2e|%regexp-archive|%tsllvm|tsllvm-opt|FileCheck/g, (token) =>
            quote(token === "%s" ? file : substitutions[token]!),
          ),
        })),
    ),
  )
).flat();

const failures = (
  await pool(runs, CPUS, async ({ file, cmd }) => {
    const out = await run(["bash", "-o", "pipefail", "-c", cmd], { env });
    return out.code === 0
      ? null
      : `FAIL ${relative(dir, file)}\n  $ ${cmd}\n${out.stdout}${out.stderr}`;
  })
).filter(Boolean);

for (const f of failures) console.log(f);
console.log(`filecheck: ${runs.length - failures.length}/${runs.length} RUN lines in ${files.length} files passed`);
if (failures.length) process.exit(1);
