// Select the CodeQL languages a pull request can affect.
import { appendFileSync, readFileSync } from "node:fs";
import { changedPaths } from "./ci-plan.ts";

export const languages = ["actions", "c-cpp", "javascript-typescript", "rust"] as const;
type Language = typeof languages[number];

// Kept in step with paths-ignore in .github/codeql/codeql-config.yml: no
// analysis reads these, so changes under them select nothing.
const ignored = /^(?:tests\/(?:e2e|filecheck|host-io|intl)|conformance|bench|third_party)\//;
// The configuration and this selection change every analysis.
const shared = /^(?:\.github\/codeql\/|\.github\/workflows\/codeql\.yml$|scripts\/codeql-plan\.ts$)/;

// Analyses use build-mode none, so only the files each extractor reads
// matter. Rust also resolves crates from the Cargo manifests and lockfile.
// The JavaScript extractor also reads JSON, YAML, HTML and XML.
const inputs: [Language, RegExp][] = [
  ["actions", /^\.github\/.*\.ya?ml$/],
  ["c-cpp", /\.(?:c|cc|cpp|cxx|h|hh|hpp|inc|def|td)$/],
  ["javascript-typescript", /\.(?:[cm]?[jt]sx?|json|ya?ml|html?|xml)$/],
  ["rust", /(?:\.rs|(?:^|\/)Cargo\.(?:toml|lock)|(?:^|\/)rust-toolchain(?:\.toml)?)$/],
];

/** Languages to analyze; every language when the changed paths are unknown. */
export function codeqlLanguages(paths: string[] | undefined): Language[] {
  if (paths === undefined || paths.some((path) => shared.test(path))) return [...languages];
  return languages.filter((language) => {
    const input = inputs.find(([name]) => name === language)![1];
    return paths.some((path) => !ignored.test(path) && input.test(path));
  });
}

function main() {
  const { GITHUB_EVENT_NAME, GITHUB_EVENT_PATH, GITHUB_REPOSITORY, GITHUB_OUTPUT } = process.env;
  let paths: string[] | undefined;
  if (GITHUB_EVENT_NAME === "pull_request") {
    const pull = JSON.parse(readFileSync(GITHUB_EVENT_PATH!, "utf8")).pull_request as { number: number };
    try {
      paths = changedPaths(pull.number, GITHUB_REPOSITORY!);
    } catch (error) {
      console.warn("Unable to determine changed paths; analyzing every language", error);
    }
  }
  const selected = codeqlLanguages(paths);
  const skipped = languages.filter((language) => !selected.includes(language));
  console.log(paths === undefined ? "all languages" : "changed paths", selected);
  appendFileSync(GITHUB_OUTPUT!, `languages=${JSON.stringify(selected)}\nskipped=${JSON.stringify(skipped)}\n`);
}

if (import.meta.main) main();
