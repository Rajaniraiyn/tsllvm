// Compare two standalone emitters with the same parser and native helper ABI.
import { execFileSync } from "node:child_process";
import { mkdtempSync, rmSync, statSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";

const llvmConfig = process.env.LLVM_CONFIG ?? "llvm-config";
const clang = process.env.TSLLVM_CLANG ?? "clang";
const clangxx = process.env.CXX ?? "clang++";
const scratch = mkdtempSync(join(tmpdir(), "tsllvm-regexp-emitters-"));
try {
  const common = ["-O2", "-ffunction-sections", "-fdata-sections", "-Iruntime", "-Ithird_party/ryu"];
  const run = (program: string, args: string[]) => execFileSync(program, args, { stdio: "inherit" });
  const config = (...args: string[]) =>
    execFileSync(llvmConfig, args, { encoding: "utf8" }).trim().split(/\s+/).filter(Boolean);
  const decimal = join(scratch, "decimal.o");
  run(clangxx, ["-std=c++17", "-O2", "-fno-strict-aliasing", "-fno-exceptions", "-fno-rtti",
    "-Ithird_party/fast_float/include", "-c", "runtime/tsllvm_decimal.cpp", "-o", decimal]);
  const linker = ["-Wl,--gc-sections", "-s", decimal, "target/ci/libtsllvm_regexp.a", "-lm", "-ldl", "-pthread"];
  const source = "bench/regexp-emitter.c";
  const probe = join(scratch, "probe.o");
  const backend = join(scratch, "llvm.o");
  const baseline = join(scratch, "native");
  const llvm = join(scratch, "llvm");
  run(clang, [...common, source, ...linker, "-o", baseline]);
  run(clang, [...common, "-DTSLLVM_BENCH_LLVM", "-c", source, "-o", probe]);
  run(clangxx, [...config("--cxxflags"), ...common, "-c", "bench/regexp-llvm.cpp", "-o", backend]);
  run(clangxx, [probe, backend, ...linker,
    ...config("--link-static", "--libfiles", "orcjit", "nativecodegen"),
    ...config("--link-static", "--system-libs", "orcjit", "nativecodegen"), "-o", llvm]);
  for (const [name, path] of [["direct", baseline], ["static LLVM", llvm]]) {
    console.log(`${name}: ${statSync(path).size} bytes (stripped executable)`);
    run(path, []);
  }
} finally {
  rmSync(scratch, { recursive: true, force: true });
}
