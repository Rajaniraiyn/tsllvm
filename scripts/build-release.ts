import { execFileSync } from "node:child_process";
import { platform } from "node:os";
import { resolve } from "node:path";

const env: NodeJS.ProcessEnv = { ...process.env, TSLLVM_STATIC_LLVM: "1" };
if (platform() === "linux") {
  execFileSync("cargo", ["rustc", "--release", "--locked", "-p", "tsllvm-regexp",
    "--features", "native", "--crate-type", "staticlib"], { env, stdio: "inherit" });
  env.TSLLVM_EMBED_REGEXP = resolve("target/release/libtsllvm_regexp.a");
}
execFileSync("cargo", ["build", "--release", "--locked", "-p", "tsllvm"], {
  env, stdio: "inherit",
});
