import { mkdirSync, mkdtempSync, rmSync } from "node:fs";
import { join } from "node:path";
import { ROOT, run } from "./lib.ts";

if (process.platform === "linux" || process.platform === "darwin") {
  const base = process.env.TMPDIR || join(ROOT, "target");
  mkdirSync(base, { recursive: true });
  const work = mkdtempSync(join(base, "tsllvm-host-io-"));
  try {
    const exe = join(work, "cancellation");
    for (const command of [
      ["clang-23", "-O1", "-g", "-fsanitize=address", "-fno-omit-frame-pointer",
        "-pthread", join(ROOT, "tests/host-io/cancellation.c"), "-o", exe],
      [exe],
    ]) {
      const result = await run(command, { cwd: work, timeoutMs: 20_000 });
      if (result.code !== 0 || result.timedOut)
        throw new Error(`${command.join(" ")}: ${result.timedOut ? "timed out" : result.code}\n${result.stderr}`);
    }
  } finally {
    rmSync(work, { recursive: true, force: true });
  }
}
