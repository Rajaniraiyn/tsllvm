import { execFileSync } from "node:child_process";
import { cpSync, mkdirSync, mkdtempSync, renameSync, rmSync } from "node:fs";
import { basename, dirname, join, resolve } from "node:path";

const [output] = process.argv.slice(2);
if (!output) throw new Error("expected a Temporal provider bitcode output path");
const destination = resolve(output);
mkdirSync(dirname(destination), { recursive: true });
const work = mkdtempSync(join(dirname(destination), ".temporal-"));
try {
  const source = join(work, "temporal");
  cpSync("third_party/temporal", source, {
    recursive: true,
    filter: (path) => basename(path) !== ".git",
  });
  execFileSync("git", [
    "apply",
    "--unsafe-paths",
    "--directory",
    source,
    "third_party/patches/temporal/0001-capi-duration-features.patch",
    "third_party/patches/temporal/0002-capi-fixed-offset-instant.patch",
  ], { stdio: "inherit" });
  const launcher = join(work, "provider");
  cpSync("third_party/temporal-provider", launcher, { recursive: true });
  const bitcode = join(work, "temporal.bc");
  execFileSync(process.env.CARGO ?? "cargo", [
    "rustc", "--locked", "--release", "--manifest-path", join(launcher, "Cargo.toml"),
    "-j6", "--lib", "--", `--emit=llvm-bc=${bitcode}`,
  ], {
    stdio: "inherit",
    env: { ...process.env, CARGO_TARGET_DIR: resolve(process.env.CARGO_TARGET_DIR ?? "target") },
  });
  renameSync(bitcode, destination);
} finally {
  rmSync(work, { recursive: true, force: true });
}
