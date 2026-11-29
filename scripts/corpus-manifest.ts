export const sources = {
  minimist: {
    repo: "minimistjs/minimist",
    version: "1.2.8",
    revision: "6901ee286bc4c16da6830b48b46ce1574703cea1",
    license: "MIT",
    licenseFile: "LICENSE",
    files: {
      "LICENSE": "435a6722c786b0a56fbe7387028f1d9d3f3a2d0fb615bb8fee118727c3f59b7b",
      "example/parse.js": "455d394742f158414af7197eb4259d75d71b97fd638cbd83c58c860ce1edbee3",
      "index.js": "9cf5e83d36697a92d8af11e000f513ac30a3464bbb024850f9ffdeb1edf59848",
    },
  },
  json5: {
    repo: "json5/json5",
    version: "2.2.3",
    revision: "c3a75242772a5026a49c4017a16d9b3543b62776",
    license: "MIT",
    licenseFile: "LICENSE.md",
    files: {
      "LICENSE.md": "53e59feb13058722d977c699eb0407c7bce2f93c949b681bbd2ff31698535927",
      "lib/cli.js": "5625791d31c1a385ca8e8823119fc659b61cd53957b2bd494bc8941486684bd4",
      "lib/index.js": "e7b7e397d488b168e08e867d599f2ea4ce8e64a65a94cb91bb26584df3234700",
      "lib/parse.js": "a0a7c71884a9b55f336da99227c901993b5c4af975adfa21ad1af1e873e605ba",
      "lib/stringify.js": "2da4304f0fd2eeb02bde5914abc3ed03fad91f9f7972d96e407b927a8d209609",
      "lib/unicode.js": "13b9e922ff410bec1cc288cf229e6e3b30941ccd86e910cd507fb72a8eac7fe1",
      "lib/util.js": "2a72dabfd1dc982a11749b561809de1e4eb1f47a5baa17520633693bbce4679d",
      "package.json": "1927c4592e3811cf9b8c86e568df1c41a373b628b4b322f88872395ef87e2ba5",
      "test/test.json5": "5fbf7a198903dfb7a682eae0309dcc21d4e504dae43217f016dba84bbc884c5f",
    },
  },
  lodash: {
    repo: "lodash/lodash",
    version: "4.17.21",
    revision: "f299b52f39486275a9e6483b60a410e06520c538",
    license: "MIT",
    licenseFile: "LICENSE",
    files: {
      "LICENSE": "f71e8ed126b46346494aad5486874cd8f0aafe95092ed67d2e3cb6110f939abc",
      "lodash.js": "4c04561befdf653aef017a42ac5addf68ea943cdfca6bdee5ce04e04e8139f54",
    },
  },
  octane: {
    repo: "chromium/octane",
    version: "2.0",
    revision: "570ad1ccfe86e3eecba0636c8f932ac08edec517",
    license: "BSD-3-Clause",
    licenseFile: "LICENSE",
    files: {
      "LICENSE": "cf853177951c6de1b17c029b66edf71f8b194cca1722339a7b5def4e8165aaaa",
      "base.js": "216612c2e7096a02b3e52b57e9cf9351bbaf180d60938d5c60b85fd756232733",
      "deltablue.js": "6c4784e82f3e8f5c18306d289653d08b17b38838f1bac16b38611d7318fa5a36",
      "richards.js": "1246a64a24b931158bf01c24640343259fa74b0226e73bad630bd1f686aa0fa7",
    },
  },
};

export type SourceId = keyof typeof sources;

export interface Program {
  id: string;
  group: string;
  entry: string;
  source?: SourceId;
  args?: string[];
  // Prefix upstream classic scripts to a local driver in their original load order.
  scripts?: string[];
}

export const programs: Program[] = [
  { id: "euclid", group: "Algorithms", entry: "euclid.js" },
  { id: "stream-checksum", group: "Algorithms", entry: "stream-checksum.js" },
  { id: "cli-options", group: "CLI", entry: "options.js", args: ["--format=json", "one.txt", "two.txt"] },
  {
    id: "minimist-example",
    group: "CLI",
    source: "minimist",
    entry: "example/parse.js",
    args: ["-x", "3", "-y", "4", "-n5", "-abc", "--beep=boop", "--no-ding", "foo", "bar", "baz"],
  },
  {
    id: "json5-cli",
    group: "Packages",
    source: "json5",
    entry: "lib/cli.js",
    args: ["--space", "2", "test/test.json5"],
  },
  { id: "lodash-orders", group: "Packages", source: "lodash", entry: "lodash-orders.cjs" },
  {
    id: "octane-richards",
    group: "Benchmarks",
    source: "octane",
    entry: "octane-richards.js",
    scripts: ["base.js", "richards.js"],
  },
  {
    id: "octane-deltablue",
    group: "Benchmarks",
    source: "octane",
    entry: "octane-deltablue.js",
    scripts: ["base.js", "deltablue.js"],
  },
  { id: "console-wrapper", group: "Application patterns", entry: "console-wrapper.js" },
  { id: "event-listeners", group: "Application patterns", entry: "event-listeners.cjs" },
  { id: "mini-test", group: "Application patterns", entry: "mini-test.js" },
];
