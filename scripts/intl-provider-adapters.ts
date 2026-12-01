import { execFileSync } from "node:child_process";
import { cpSync, mkdtempSync, renameSync, rmSync } from "node:fs";
import { join } from "node:path";

import { ROOT } from "./lib.ts";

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
export function buildAdapterArchive(provider: string): void {
  const work = mkdtempSync(join(provider, ".adapters-"));
  try {
    const include = join(provider, "include");
    const cc = process.env.CC ?? "cc";
    const objects = sources.map((name) => {
      const source = join(ROOT, "runtime", name);
      const object = join(work, `${name}.o`);
      execFileSync(cc, [
        "-std=c11", "-O2", "-fPIC", "-ffunction-sections", "-fdata-sections",
        "-DU_STATIC_IMPLEMENTATION", "-Wall", "-Wextra", "-Werror", "-I", include,
        "-c", `${source}.c`, "-o", object,
      ], { stdio: "inherit" });
      cpSync(`${source}.h`, join(include, `${name}.h`));
      return object;
    });
    const archive = join(work, "libtsllvmicu.a");
    execFileSync(process.env.AR ?? "ar", ["rcs", archive, ...objects], { stdio: "inherit" });
    renameSync(archive, join(provider, "lib", "libtsllvmicu.a"));
  } finally {
    rmSync(work, { recursive: true, force: true });
  }
}
