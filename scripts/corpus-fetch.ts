// Fetch only the pinned files needed by the corpus. No package installation.
import { createHash } from "node:crypto";
import { mkdir, mkdtemp, readFile, rename, rm, writeFile } from "node:fs/promises";
import { dirname, join } from "node:path";
import { ROOT, pool } from "./lib.ts";
import { type SourceId, sources } from "./corpus-manifest.ts";

export async function fetchSource(id: SourceId): Promise<Map<string, Buffer>> {
  const { repo, revision, files } = sources[id];
  const cache = join(ROOT, ".cache/corpus", id, revision);
  const entries = await pool(Object.entries(files), 4, async ([file, sha]) => {
    const digest = (bytes: Buffer) => createHash("sha256").update(bytes).digest("hex");
    const path = join(cache, file);
    const cached = await readFile(path).catch((error: NodeJS.ErrnoException) => {
      if (error.code !== "ENOENT") throw error;
    });
    if (cached && digest(cached) === sha) return [file, cached] as const;

    const url = `https://raw.githubusercontent.com/${repo}/${revision}/${file}`;
    const response = await fetch(url, { signal: AbortSignal.timeout(15_000) });
    if (!response.ok) throw new Error(`${url}: HTTP ${response.status}`);
    const bytes = Buffer.from(await response.arrayBuffer());
    if (digest(bytes) !== sha) throw new Error(`SHA-256 mismatch for ${url}`);

    const parent = dirname(path);
    await mkdir(parent, { recursive: true });
    const temp = await mkdtemp(join(parent, ".download-"));
    try {
      const download = join(temp, "file");
      await writeFile(download, bytes);
      await rename(download, path);
    } finally {
      await rm(temp, { recursive: true, force: true });
    }
    return [file, bytes] as const;
  });
  return new Map(entries);
}

if (import.meta.main) {
  for (const id of Object.keys(sources) as SourceId[]) {
    const files = await fetchSource(id);
    console.log(`${id}@${sources[id].version}: verified ${files.size} files`);
  }
}
