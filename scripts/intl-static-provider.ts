// Prepare the native ICU4C code and its full Node-compatible common data.
import { execFileSync } from "node:child_process";
import { createHash } from "node:crypto";
import { cpSync, mkdirSync, mkdtempSync, readFileSync, renameSync, rmSync, writeFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";

import { dataFile, extractOracleData } from "./intl-oracle-data.ts";

// Keep in sync with Node's tools/icu/current_ver.dep.
const sourceDigest = "3a2e7a47604ba702f345878308e6fefeca612ee895cf4a5f222e7955fabfe0c0";
const sourceUrl = "https://github.com/unicode-org/icu/releases/download/release-78.3/icu4c-78.3-sources.tgz";

function run(tool: string, args: string[], cwd: string, env = process.env): void {
  execFileSync(tool, args, { cwd, env, stdio: "inherit" });
}

async function buildProvider(destination: string, jobs: number, source: string | undefined): Promise<void> {
  const scratch = mkdtempSync(join(dirname(destination), ".intl-"));
  try {
    const result = join(scratch, "provider");
    const library = join(result, "lib");
    mkdirSync(library, { recursive: true });
    extractOracleData(join(library, dataFile));

    const archive = join(scratch, "icu-source.tgz");
    if (source) {
      cpSync(source, archive);
    } else {
      const response = await fetch(sourceUrl, { signal: AbortSignal.timeout(120_000) });
      if (!response.ok) throw new Error(`ICU source download failed (HTTP ${response.status})`);
      writeFileSync(archive, Buffer.from(await response.arrayBuffer()));
    }
    if (createHash("sha256").update(readFileSync(archive)).digest("hex") !== sourceDigest) {
      throw new Error("ICU source archive digest does not match the Node source pin");
    }
    run("tar", ["-xzf", archive], scratch);

    const sourceRoot = join(scratch, "icu", "source");
    const build = join(scratch, "build");
    mkdirSync(build);
    const flags = "-O2 -fPIC -ffunction-sections -fdata-sections";
    run(join(sourceRoot, "configure"), [
      "--disable-shared", "--enable-static", "--with-data-packaging=archive",
      "--disable-tests", "--disable-samples", "--disable-extras", "--disable-tools",
    ], build, { ...process.env, CFLAGS: flags, CXXFLAGS: flags });
    mkdirSync(join(build, "lib"), { recursive: true });
    for (const component of ["common", "i18n"]) {
      run("make", [`-j${jobs}`], join(build, component));
    }
    for (const name of ["libicuuc.a", "libicui18n.a"]) {
      cpSync(join(build, "lib", name), join(library, name));
    }
    const headers = join(result, "include", "unicode");
    mkdirSync(headers, { recursive: true });
    for (const component of ["common", "i18n"]) {
      cpSync(join(sourceRoot, component, "unicode"), headers, { recursive: true });
    }
    cpSync(join(scratch, "icu", "LICENSE"), join(result, "LICENSE"));

    const assembly = `
.section .rodata.icudt78_dat,"a",@progbits
.balign 16
.globl icudt78_dat
.type icudt78_dat,@object
icudt78_dat:
.incbin "${dataFile}"
.size icudt78_dat, .-icudt78_dat
.section .note.GNU-stack,"",@progbits
`;
    execFileSync(process.env.CC ?? "cc", ["-c", "-x", "assembler", "-o", "icudt78.o", "-"], {
      cwd: library,
      input: assembly,
      stdio: ["pipe", "inherit", "inherit"],
    });
    rmSync(join(library, dataFile));
    renameSync(result, destination);
  } finally {
    rmSync(scratch, { recursive: true, force: true });
  }
}

const [, , destination, concurrency = "2", archive, ...extra] = process.argv;
const jobs = Number(concurrency);
if (!destination || !Number.isInteger(jobs) || jobs < 1 || jobs > 4 || extra.length > 0) {
  throw new Error("usage: mise run intl:static-provider -- <new-directory> [jobs=2] [source-archive]");
}
await buildProvider(resolve(destination), jobs, archive ? resolve(archive) : undefined);
