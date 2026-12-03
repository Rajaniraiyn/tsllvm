import { globSync, readFileSync } from "node:fs";
import { join } from "node:path";
import { ROOT } from "./lib.ts";

export function filecheckRuns() {
  const roots = ["crates/tsllvm-backend/tests/mlir", "tests/filecheck"];
  return roots.flatMap((root) => {
    const dir = join(ROOT, root);
    return globSync("**/*.mlir", { cwd: dir }).sort().flatMap((path) => {
      const file = join(dir, path);
      return readFileSync(file, "utf8").split("\n").flatMap((source, index) => {
        const cmd = /^\s*\/\/ RUN:(.*)$/.exec(source)?.[1];
        return cmd === undefined ? [] : [{ file, id: `${path}:${index + 1}`, cmd }];
      });
    });
  });
}
