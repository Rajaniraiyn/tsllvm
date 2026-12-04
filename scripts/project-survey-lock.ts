// Resolve the survey manifest into exact, checksummed inputs:
// conformance/project-survey/lock.json. Needs npm and network; builds nothing.
// npm resolves each project's dependency tree without running install scripts;
// every tarball is downloaded once, checked against the registry's SHA-512
// integrity, and recorded with its SHA-256.
import { execFileSync } from "node:child_process";
import { createHash } from "node:crypto";
import { mkdir, mkdtemp, readFile, rm, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { fetchPinned, pool, ROOT } from "./lib.ts";
import { type GithubSource, projects, tools } from "./project-survey-manifest.ts";

export interface LockedPackage {
  /** Install path relative to the project root, e.g. node_modules/a/node_modules/b. */
  path: string;
  name: string;
  version: string;
  url: string;
  sha256: string;
  license: string;
}
export interface LockedGithub {
  repo: string;
  revision: string;
  license: string;
  files: Record<string, string>;
}
export interface Lock {
  tools: Record<string, LockedPackage[]>;
  npm: Record<string, LockedPackage[]>;
  github: Record<string, LockedGithub>;
}

interface NpmLockEntry {
  version?: string;
  resolved?: string;
  integrity?: string;
  license?: string;
  dev?: boolean;
  link?: boolean;
  os?: string[];
  cpu?: string[];
}

const sha256By = new Map<string, Promise<string>>();
function tarballDigest(url: string, integrity: string): Promise<string> {
  let digest = sha256By.get(url);
  if (!digest) {
    const [algorithm, base64] = integrity.split(/-(.*)/s) as [string, string];
    digest = fetchPinned(url, Buffer.from(base64, "base64").toString("hex"), algorithm)
      .then((bytes) => createHash("sha256").update(bytes).digest("hex"));
    sha256By.set(url, digest);
  }
  return digest;
}

const supported = (values: string[] | undefined, wanted: string) =>
  !values || values.some((value) => value === wanted) ||
  (values.every((value) => value.startsWith("!")) && !values.includes("!" + wanted));

async function resolveNpm(id: string, dependencies: Record<string, string>): Promise<LockedPackage[]> {
  const dir = await mkdtemp(join(tmpdir(), `survey-lock-${id}-`));
  try {
    await writeFile(join(dir, "package.json"), JSON.stringify({ name: `survey-${id}`, private: true, dependencies }));
    execFileSync("npm", ["install", "--package-lock-only", "--ignore-scripts", "--no-audit", "--no-fund",
      "--registry=https://registry.npmjs.org/"], { cwd: dir, stdio: ["ignore", "ignore", "inherit"] });
    const lock = JSON.parse(await readFile(join(dir, "package-lock.json"), "utf8")) as {
      packages: Record<string, NpmLockEntry>;
    };
    const entries = Object.entries(lock.packages).filter(([path, entry]) =>
      path !== "" && !entry.dev && !entry.link && supported(entry.os, "linux") && supported(entry.cpu, "x64"));
    return await pool(entries, 8, async ([path, entry]) => {
      if (!entry.resolved || !entry.integrity || !entry.version) throw new Error(`${id}: ${path} is not pinned`);
      return {
        path,
        name: path.slice(path.lastIndexOf("node_modules/") + "node_modules/".length),
        version: entry.version,
        url: entry.resolved,
        sha256: await tarballDigest(entry.resolved, entry.integrity),
        license: entry.license ?? "UNKNOWN",
      };
    });
  } finally {
    await rm(dir, { recursive: true, force: true });
  }
}

async function github(url: string) {
  const headers: Record<string, string> = { accept: "application/vnd.github+json" };
  if (process.env.GH_TOKEN) headers.authorization = `Bearer ${process.env.GH_TOKEN}`;
  const response = await fetch(`https://api.github.com/${url}`, { headers });
  if (!response.ok) throw new Error(`${url}: HTTP ${response.status}`);
  return response.json() as Promise<any>;
}

async function resolveGithub(source: GithubSource): Promise<LockedGithub> {
  const revision: string = (await github(`repos/${source.repo}/commits/${source.ref}`)).sha;
  const tree = await github(`repos/${source.repo}/git/trees/${revision}?recursive=1`);
  const paths = (tree.tree as { path: string; type: string }[])
    .filter(({ path, type }) => type === "blob" && source.include.test(path) && !source.exclude?.test(path))
    .map(({ path }) => path).sort();
  const files = Object.fromEntries(await pool(paths, 8, async (path) => {
    const response = await fetch(`https://raw.githubusercontent.com/${source.repo}/${revision}/${path}`);
    if (!response.ok) throw new Error(`${source.repo}/${path}: HTTP ${response.status}`);
    const bytes = Buffer.from(await response.arrayBuffer());
    return [path, createHash("sha256").update(bytes).digest("hex")] as const;
  }));
  return { repo: source.repo, revision, license: source.license, files };
}

async function main() {
  const lock: Lock = { tools: {}, npm: {}, github: {} };
  for (const [name, version] of Object.entries(tools)) {
    lock.tools[name] = await resolveNpm(`tool-${name}`, { [name]: version });
  }
  for (const project of projects) {
    if (project.npm) lock.npm[project.id] = await resolveNpm(project.id, project.npm);
    if (project.github) lock.github[project.id] = await resolveGithub(project.github);
    console.error(`locked ${project.id}`);
  }
  const out = join(ROOT, "conformance/project-survey");
  await mkdir(out, { recursive: true });
  await writeFile(join(out, "lock.json"), JSON.stringify(lock, null, 1) + "\n");
}

if (import.meta.main) await main();
