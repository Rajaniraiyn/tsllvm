// Prepare the native ICU4C code and its full Node-compatible common data.
import { execFileSync } from "node:child_process";
import { cpSync, mkdirSync, mkdtempSync, readFileSync, renameSync, rmSync, writeFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";

import { checkDigest, fetchPinned, ROOT } from "./lib.ts";
import { assembleIcuData, dataFile, extractOracleData } from "./intl-oracle-data.ts";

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
      writeFileSync(archive, checkDigest(readFileSync(source), sourceDigest, source));
    } else {
      writeFileSync(archive, await fetchPinned(sourceUrl, sourceDigest));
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

    buildAdapterArchive(result);
    assembleIcuData(join(library, dataFile), join(library, "icudt78.o"));
    rmSync(join(library, dataFile));
    renameSync(result, destination);
  } finally {
    rmSync(scratch, { recursive: true, force: true });
  }
}

const sources = [
  "tsllvm_icu_provider", "tsllvm_icu_formatted", "tsllvm_icu_number", "tsllvm_icu_number_parts", "tsllvm_icu_date", "tsllvm_icu_timezone", "tsllvm_icu_collator",
  "tsllvm_icu_plural", "tsllvm_icu_plural_locale", "tsllvm_icu_relative", "tsllvm_icu_relative_locale",
  "tsllvm_icu_number_range", "tsllvm_icu_date_parts", "tsllvm_icu_date_range", "tsllvm_icu_date_info",
  "tsllvm_icu_segmenter", "tsllvm_icu_list", "tsllvm_icu_display_names",
  "tsllvm_icu_number_locale", "tsllvm_icu_collator_locale", "tsllvm_icu_date_locale", "tsllvm_icu_locale_profile",
  "tsllvm_icu_list_locale",
  "tsllvm_icu_locale", "tsllvm_icu_locale_week", "tsllvm_icu_locale_info",
  "tsllvm_icu_locale_case",
  "tsllvm_intl_locale_tag", "tsllvm_intl_lookup",
];

// Each service occupies its own archive member. Link only the members whose
// entry points are demanded by the program.
function buildAdapterArchive(provider: string): void {
  const work = mkdtempSync(join(provider, ".adapters-"));
  try {
    const include = join(provider, "include");
    const cc = process.env.CC ?? "cc";
    const objects = sources.map((name) => {
      const source = join(ROOT, "runtime", name);
      const object = join(work, `${name}.o`);
      run(cc, [
        "-std=c11", "-O2", "-fPIC", "-ffunction-sections", "-fdata-sections",
        "-DU_STATIC_IMPLEMENTATION", "-Wall", "-Wextra", "-Werror", "-I", include,
        "-c", `${source}.c`, "-o", object,
      ], ROOT);
      cpSync(`${source}.h`, join(include, `${name}.h`));
      return object;
    });
    const archive = join(work, "libtsllvmicu.a");
    run(process.env.AR ?? "ar", ["rcs", archive, ...objects], ROOT);
    renameSync(archive, join(provider, "lib", "libtsllvmicu.a"));
  } finally {
    rmSync(work, { recursive: true, force: true });
  }
}

const [, , destination, concurrency = "2", archive, ...extra] = process.argv;
const jobs = Number(concurrency);
if (!destination || !Number.isInteger(jobs) || jobs < 1 || jobs > 4 || extra.length > 0) {
  throw new Error("usage: mise run intl:static-provider -- <new-directory> [jobs=2] [source-archive]");
}
await buildProvider(resolve(destination), jobs, archive ? resolve(archive) : undefined);
