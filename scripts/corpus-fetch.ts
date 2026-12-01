// Fetch only the pinned files needed by the corpus. No package installation.
import { createHash } from "node:crypto";
import { mkdir, mkdtemp, readFile, rename, rm, writeFile } from "node:fs/promises";
import { dirname, join } from "node:path";
import { setTimeout as delay } from "node:timers/promises";
import { ROOT, pool } from "./lib.ts";
import { type SourceId, sources } from "./corpus-manifest.ts";

export async function downloadCorpusFile(url: string): Promise<Buffer> {
  const backoff = [1_000, 2_000, 4_000];
  for (let attempt = 0; ; attempt++) {
    const response = await fetch(url, { signal: AbortSignal.timeout(15_000) });
    if (response.ok) return Buffer.from(await response.arrayBuffer());
    await response.body?.cancel();
    const fallback = backoff[attempt];
    const failure = `${url}: HTTP ${response.status}`;
    if (response.status !== 429 || fallback === undefined) throw new Error(failure);

    const retryAfter = response.headers.get("Retry-After");
    const requested = retryAfter === null ? NaN : /^\d+$/.test(retryAfter)
      ? Number(retryAfter) * 1_000
      : Date.parse(retryAfter) - Date.now();
    const wait = Number.isNaN(requested) ? fallback : Math.max(0, requested);
    if (wait > 15_000) throw new Error(failure);
    await delay(wait);
  }
}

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
    const bytes = await downloadCorpusFile(url);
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
