import { createHash } from "node:crypto";
import { createReadStream, globSync, realpathSync, statSync } from "node:fs";
import { delimiter, dirname, isAbsolute, join, resolve } from "node:path";
import { which } from "./lib.ts";

export async function compileCacheAnchor(compiler: string, revision: string, runtimeLink: string) {
  const directory = dirname(realpathSync(compiler));
  const environment = Object.entries(process.env).filter(([key]) =>
    key.startsWith("TSLLVM_") || [
      "PATH", "LD_LIBRARY_PATH", "DYLD_LIBRARY_PATH", "LIBRARY_PATH", "SDKROOT",
      "MACOSX_DEPLOYMENT_TARGET",
    ].includes(key)).sort(([a], [b]) => a.localeCompare(b, "en"));
  const anchor = createHash("sha256").update(JSON.stringify([
    "test262-exec-v5", revision, compiler, process.platform, process.arch, runtimeLink, environment,
  ]));
  const provider = resolve(process.env.TSLLVM_INTL_PROVIDER ?? join(directory, "intl-provider"));
  const archive = process.env.TSLLVM_REGEXP_ARCHIVE;
  const linker = process.env.TSLLVM_CC ?? "cc";
  const linkerPath = isAbsolute(linker) || linker.includes("/") ? resolve(linker) : which(linker);
  const libraryDirs = [
    directory, resolve(directory, "../lib"),
    ...[process.env.LD_LIBRARY_PATH, process.env.DYLD_LIBRARY_PATH]
      .flatMap((value) => value?.split(delimiter).filter(Boolean) ?? []),
  ];
  const inputs = [
    compiler,
    ...globSync("lib/**/*.{a,o}", { cwd: provider, followSymlinks: true }).map((name) => join(provider, name)),
    ...(archive === undefined
      ? [join(directory, "libtsllvm_regexp.a"), resolve(directory, "../libtsllvm_regexp.a")]
      : [resolve(archive)]),
    ...(linkerPath ? [linkerPath] : []),
    ...libraryDirs.flatMap((dir) =>
      globSync("lib{LLVM,MLIR}*.{dylib,so,so.*}", { cwd: dir }).map((name) => resolve(dir, name))),
  ];
  const hashed = new Map<string, string>();
  for (const input of [...new Set(inputs)].sort()) {
    if (!statSync(input, { throwIfNoEntry: false })?.isFile()) {
      anchor.update(JSON.stringify([input, null]));
      continue;
    }
    const path = realpathSync(input);
    let digest = hashed.get(path);
    if (digest === undefined) {
      const file = createHash("sha256");
      for await (const chunk of createReadStream(path)) file.update(chunk);
      digest = file.digest("hex");
      hashed.set(path, digest);
    }
    anchor.update(JSON.stringify([input, digest]));
  }
  return anchor;
}
