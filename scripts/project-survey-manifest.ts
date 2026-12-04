// Real-project readiness survey: pinned projects and their drivers.
// `node scripts/project-survey-lock.ts` resolves `npm` and `github` into
// conformance/project-survey/lock.json (exact tarballs and files, SHA-256, licenses).

export type Tier = 1 | 2 | 3 | 4;
export type Kind =
  // Run the driver once and compare stdout, stderr and exit status with Node.
  | "run"
  // Start a server, compare a few responses, then measure throughput with a fixed local client.
  | "server"
  // Run with 1, 2 and 4 workers (argv[2]) and compare scaling.
  | "threads"
  // Run at scale 1 and 10 (argv[2]) to report RSS growth and steady-state throughput.
  | "long";

export interface GithubSource {
  repo: string;
  /** Tag or commit; the lock records the commit. */
  ref: string;
  /** Files to stage, matched against repository paths. */
  include: RegExp;
  exclude?: RegExp;
  license: string;
}

export interface Project {
  id: string;
  tier: Tier;
  kind: Kind;
  /** Driver under conformance/project-survey/drivers/, staged at the project root. */
  driver: string;
  /** Exact npm versions installed with their resolved dependency tree. */
  npm?: Record<string, string>;
  /** TypeScript sources compiled directly; the Node oracle runs their `typescript` transpile. */
  github?: GithubSource;
  args?: string[];
  env?: Record<string, string>;
  /** Packages too large for the default compile budget get the stretch budget. */
  stretch?: boolean;
  /** Pages of note shown in the report. */
  note?: string;
}

// The Node oracle for tier 2 runs `typescript` transpile output of the original sources.
export const tools = { typescript: "6.0.3" };

export const projects: Project[] = [
  // Tier 1: libraries driven by a small deterministic script.
  { id: "lodash", tier: 1, kind: "run", driver: "lodash.cjs", npm: { lodash: "4.18.1" } },
  { id: "date-fns", tier: 1, kind: "run", driver: "date-fns.mjs", npm: { "date-fns": "4.4.0" } },
  { id: "zod", tier: 1, kind: "run", driver: "zod.mjs", npm: { zod: "4.6.7" } },
  { id: "yaml", tier: 1, kind: "run", driver: "yaml.mjs", npm: { yaml: "2.9.1" } },
  { id: "marked", tier: 1, kind: "run", driver: "marked.mjs", npm: { marked: "18.4.0" } },
  { id: "markdown-it", tier: 1, kind: "run", driver: "markdown-it.mjs", npm: { "markdown-it": "15.0.3" } },
  { id: "acorn", tier: 1, kind: "run", driver: "acorn.mjs", npm: { acorn: "8.19.0", "acorn-walk": "8.3.4" } },
  { id: "semver", tier: 1, kind: "run", driver: "semver.cjs", npm: { semver: "7.8.6" } },
  { id: "uuid", tier: 1, kind: "run", driver: "uuid.mjs", npm: { uuid: "14.0.3" } },
  { id: "nanoid", tier: 1, kind: "run", driver: "nanoid.mjs", npm: { nanoid: "6.0.2" } },
  { id: "chalk", tier: 1, kind: "run", driver: "chalk.mjs", npm: { chalk: "6.0.1" } },
  {
    id: "debug", tier: 1, kind: "run", driver: "debug.cjs", npm: { debug: "4.4.3" },
    env: { DEBUG: "app:*", DEBUG_HIDE_DATE: "1", DEBUG_COLORS: "0" },
  },
  { id: "minimatch", tier: 1, kind: "run", driver: "minimatch.mjs", npm: { minimatch: "11.0.10" } },
  { id: "ajv", tier: 1, kind: "run", driver: "ajv.cjs", npm: { ajv: "8.20.0" } },
  { id: "immer", tier: 1, kind: "run", driver: "immer.mjs", npm: { immer: "11.2.14" } },
  { id: "ramda", tier: 1, kind: "run", driver: "ramda.cjs", npm: { ramda: "0.32.0" } },
  { id: "rxjs", tier: 1, kind: "run", driver: "rxjs.cjs", npm: { rxjs: "7.8.2" } },
  { id: "eventemitter3", tier: 1, kind: "run", driver: "eventemitter3.cjs", npm: { eventemitter3: "5.0.4" } },
  { id: "validator", tier: 1, kind: "run", driver: "validator.cjs", npm: { validator: "13.15.35" } },
  { id: "qs", tier: 1, kind: "run", driver: "qs.cjs", npm: { qs: "6.17.1" } },
  { id: "iconv-lite", tier: 1, kind: "run", driver: "iconv-lite.cjs", npm: { "iconv-lite": "0.7.3" } },
  { id: "pako", tier: 1, kind: "run", driver: "pako.mjs", npm: { pako: "3.0.3" } },
  { id: "js-yaml", tier: 1, kind: "run", driver: "js-yaml.mjs", npm: { "js-yaml": "5.5.0" } },

  // Tier 2: TypeScript sources compiled directly.
  {
    id: "ts-mitt", tier: 2, kind: "run", driver: "ts-mitt.ts",
    github: {
      repo: "developit/mitt", ref: "6b41670516ed8e8b738612f60491995470aa63b3", license: "MIT",
      include: /^(?:src\/index\.ts|LICENSE|package\.json|tsconfig\.json)$/,
    },
  },
  {
    id: "ts-neverthrow", tier: 2, kind: "run", driver: "ts-neverthrow.ts",
    github: {
      repo: "supermacro/neverthrow", ref: "v8.2.0", license: "MIT",
      include: /^(?:src\/.*\.ts|LICENSE|package\.json|tsconfig\.json)$/,
    },
  },
  {
    id: "ts-pattern", tier: 2, kind: "run", driver: "ts-pattern.ts",
    github: {
      repo: "gvergnaud/ts-pattern", ref: "v5.9.2", license: "MIT",
      include: /^(?:src\/.*\.ts|LICENSE|package\.json|tsconfig\.json)$/,
    },
  },
  {
    id: "ts-superstruct", tier: 2, kind: "run", driver: "ts-superstruct.ts",
    github: {
      repo: "ianstormtaylor/superstruct", ref: "v2.0.2", license: "MIT",
      include: /^(?:src\/.*\.ts|License\.md|package\.json|tsconfig\.json)$/,
    },
  },
  {
    id: "ts-zod3", tier: 2, kind: "run", driver: "ts-zod3.ts",
    github: {
      repo: "colinhacks/zod", ref: "v3.23.8", license: "MIT",
      include: /^(?:src\/.*\.ts|LICENSE|package\.json|tsconfig\.json|configs\/tsconfig\.base\.json)$/,
      exclude: /(?:__tests__|benchmarks|playground)/,
    },
  },

  // Tier 3: applications and tools.
  {
    id: "cli-commander", tier: 3, kind: "run", driver: "cli-commander.mjs", npm: { commander: "15.1.0" },
    args: ["add", "--priority", "2", "--tag", "a", "--tag", "b", "write survey"],
  },
  {
    id: "cli-yargs", tier: 3, kind: "run", driver: "cli-yargs.mjs", npm: { yargs: "18.2.0" },
    args: ["serve", "--port", "8080", "--verbose", "--name", "survey"],
  },
  { id: "fs-glob", tier: 3, kind: "run", driver: "fs-glob.cjs", npm: { "fast-glob": "3.3.3" } },
  { id: "stream-zlib-crypto", tier: 3, kind: "run", driver: "stream-zlib-crypto.cjs" },
  { id: "http-node", tier: 3, kind: "server", driver: "http-node.cjs" },
  { id: "http-express", tier: 3, kind: "server", driver: "http-express.cjs", npm: { express: "5.3.0" }, stretch: true },
  { id: "http-fastify", tier: 3, kind: "server", driver: "http-fastify.cjs", npm: { fastify: "5.12.8" }, stretch: true },
  { id: "threads-primes", tier: 3, kind: "threads", driver: "threads-primes.cjs" },
  { id: "tool-tsc", tier: 3, kind: "run", driver: "tool-tsc.cjs", npm: { typescript: "6.0.3" }, stretch: true },
  { id: "tool-babel", tier: 3, kind: "run", driver: "tool-babel.mjs", npm: { "@babel/core": "8.1.5" }, stretch: true },
  { id: "tool-prettier", tier: 3, kind: "run", driver: "tool-prettier.mjs", npm: { prettier: "3.10.2" }, stretch: true },
  { id: "tool-eslint", tier: 3, kind: "run", driver: "tool-eslint.cjs", npm: { eslint: "10.16.0" }, stretch: true },
  { id: "tool-rollup", tier: 3, kind: "run", driver: "tool-rollup.mjs", npm: { rollup: "3.30.0" }, stretch: true,
    note: "Rollup 4 needs a native addon; 3.30.0 is the last pure-JS line." },

  // Tier 4: long-running behaviour at scale 1 and 10.
  { id: "long-marked", tier: 4, kind: "long", driver: "long-marked.mjs", npm: { marked: "18.4.0" } },
  { id: "long-yaml", tier: 4, kind: "long", driver: "long-yaml.mjs", npm: { yaml: "2.9.1" } },
  { id: "long-lodash", tier: 4, kind: "long", driver: "long-lodash.cjs", npm: { lodash: "4.18.1" } },
  { id: "long-async", tier: 4, kind: "long", driver: "long-async.mjs" },
];
