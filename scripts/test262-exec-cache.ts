import { createHash } from "node:crypto";
import { createReadStream, globSync, realpathSync, statSync } from "node:fs";
import { dirname, join, resolve } from "node:path";

const isFile = (path: string) => statSync(path, { throwIfNoEntry: false })?.isFile() ?? false;

export async function compileCacheAnchor(
  compiler: string, revision: string, runtimeLink: string, env: NodeJS.ProcessEnv,
) {
  const executable = realpathSync(compiler);
  const directory = dirname(executable);
  const anchor = createHash("sha256").update(JSON.stringify([
    revision, process.platform, process.arch, runtimeLink,
    Object.entries(env).filter(([key]) => key.startsWith("TSLLVM_")).sort(),
  ]));

  // Match the driver's host link lookup. The embedded RegExp fallback is
  // already part of the compiler bytes. ICU service selection varies by test.
  const provider = resolve(env.TSLLVM_INTL_PROVIDER ?? join(directory, "intl-provider"));
  const archiveName = "libtsllvm_regexp.a";
  const archive = env.TSLLVM_REGEXP_ARCHIVE ?? [
    join(directory, archiveName), join(dirname(directory), archiveName),
  ].find(isFile);
  const inputs = [executable, ...globSync("lib/**/*.{a,o}", { cwd: provider, followSymlinks: true })
    .map((path) => join(provider, path))];
  if (archive !== undefined) inputs.push(resolve(archive));
  for (const input of [...new Set(inputs)].sort()) {
    if (!isFile(input)) continue;
    const digest = createHash("sha256");
    for await (const chunk of createReadStream(input)) digest.update(chunk);
    anchor.update(JSON.stringify([input, digest.digest("hex")]));
  }
  return anchor;
}
