import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { rmSync, mkdtempSync } from "node:fs";
import { join, resolve } from "node:path";

import { ROOT } from "./lib.ts";

const [, , directory, ...extra] = process.argv;
if (!directory || extra.length > 0) {
  throw new Error("usage: mise run intl:check-provider -- <provider-directory>");
}

const provider = resolve(directory);
const work = mkdtempSync(join(provider, ".check-"));
try {
  const executable = join(work, "provider-check");
  const library = join(provider, "lib");
  execFileSync(process.env.CC ?? "cc", [
    "-DU_STATIC_IMPLEMENTATION", "-I", join(provider, "include"),
    "-I", join(ROOT, "runtime"), join(ROOT, "tests/intl/provider.c"),
    join(ROOT, "runtime/tsllvm_icu_number.c"), "-Wl,--gc-sections",
    join(library, "libicui18n.a"), join(library, "libicuuc.a"), join(library, "icudt78.o"),
    "-lstdc++", "-lm", "-pthread", "-o", executable,
  ], { stdio: "inherit" });

  const { icu, cldr, unicode, tz } = process.versions;
  const expected = [icu, cldr, unicode, tz];
  for (const locale of ["en-US", "de-DE", "en-IN", "ar-EG"]) {
    const formatter = new Intl.NumberFormat(locale);
    for (const number of [1234567.8915, -0, NaN, Infinity, "900719925474099312345.1295"]) {
      expected.push(formatter.format(number));
    }
  }
  assert.deepEqual(execFileSync(executable), Buffer.from(expected.join("\n") + "\n"));
  console.log("Static ICU version, tzdata and decimal output match Node");
} finally {
  rmSync(work, { recursive: true, force: true });
}
