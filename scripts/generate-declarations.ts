import { execFileSync } from "node:child_process";
import { mkdirSync, readdirSync, readFileSync, writeFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { parseArgs } from "node:util";

const { values: { check } } = parseArgs({ options: { check: { type: "boolean" } } });
const config = process.env.LLVM_CONFIG || "llvm-config";
const query = (flag: string) => execFileSync(config, [flag], { encoding: "utf8" }).trim();
const bin = query("--bindir");
const support = "crates/build_support";
const generated = join(support, "generated");
const declarations = join(support, "Declarations.td");
const cppInclude = "crates/tsllvm-backend/cpp/include";

type TableGenRecord = {
  Path: string;
  Contents: string;
  opName: string;
  opDialect: { def: string };
};
type TableGen = {
  "!instanceof": Record<string, string[]>;
} & Record<string, TableGenRecord>;

function dump(tool: string, args: string[]): TableGen {
  return JSON.parse(execFileSync(join(bin, tool), ["--dump-json", ...args], {
    encoding: "utf8", maxBuffer: 32 * 1024 * 1024,
  }));
}

const catalog = dump("llvm-tblgen", ["-I", support, declarations]);
const files = new Map(catalog["!instanceof"].CDefinitionFile.map((name) => {
  const record = catalog[name];
  return [record.Path, record.Contents];
}));

function output(path: string, contents: string) {
  if (check) {
    if (readFileSync(path, "utf8") !== contents) {
      throw new Error(`${path} is stale. Run mise run generate:declarations.`);
    }
  } else {
    mkdirSync(dirname(path), { recursive: true });
    writeFileSync(path, contents);
  }
}

for (const [path, contents] of files) output(path, contents);

function rows(path: string) {
  const contents = files.get(path);
  if (contents === undefined) throw new Error(`missing TableGen file ${path}`);
  const uncommented = contents.replace(/"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'|\/\/[^\n]*|\/\*[\s\S]*?\*\//g,
    (token) => token.startsWith("/") ? token.replace(/[^\n]/g, " ") : token);
  return [...uncommented.matchAll(/^[ \t]*(?:([A-Z][A-Z_0-9]*)\(|#include "([^"]+)")/gm)].map((start) => {
    if (start[2] !== undefined) return { kind: "include", fields: [start[2]] };
    const delimiter = /"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'|[(),]/g;
    delimiter.lastIndex = start.index + start[0].length;
    let begin = delimiter.lastIndex;
    const fields: string[] = [];
    let depth = 1;
    for (let match = delimiter.exec(uncommented); match; match = delimiter.exec(uncommented)) {
      const token = match[0];
      if (token === "(") depth++;
      if (token === ")") depth--;
      if (depth === 0 || (depth === 1 && token === ",")) {
        fields.push(uncommented.slice(begin, match.index).trim());
        begin = delimiter.lastIndex;
      }
      if (depth === 0) return { kind: start[1]!, fields };
    }
    throw new Error(`unterminated ${start[1]} in ${path}`);
  });
}

type Projection = [record: string, ...fields: number[]];

function project(path: string, select: Record<string, Projection | ((fields: string[]) => string | string[])>) {
  return rows(path).flatMap(({ kind, fields }) => {
    const projection = select[kind];
    if (projection === undefined) return [];
    if (typeof projection === "function") return projection(fields);
    const [record, ...columns] = projection;
    return [`${record}(${columns.map((index) => {
      const field = fields[index];
      if (field === undefined) throw new Error(`missing field ${index} for ${kind}`);
      return field;
    }).join(", ")})`];
  });
}

const runtimeAbi = "runtime/abi";
const intrinsicManifest = join(runtimeAbi, "tsllvm_intrinsics.def");
const typedArrays = join(runtimeAbi, "tsllvm_typed_array_intrinsics.def");
const typedArrayEffects = /^#define TYPED_ARRAY_INTRINSIC\([^\n]+\) CONSTRUCTOR\([^\n]+, (\w+)\)$/m
  .exec(files.get(intrinsicManifest)!)?.[1];
if (typedArrayEffects === undefined) throw new Error("missing typed array constructor expansion");
const intrinsicRows = [
  ...project(join(runtimeAbi, "tsllvm_console_methods.def"), {
    CONSOLE_METHOD: ["RECORD_CONSOLE_METHOD", 0, 1, 2],
  }),
  ...project(intrinsicManifest, {
    CONSOLE: ["RECORD_CONSOLE", 0, 1, 2],
    CONSTRUCTOR: ["RECORD_CONSTRUCTOR", 0, 4],
    MATH_METHOD: ["RECORD_MATH_METHOD", 0, 1, 2],
    GLOBAL_METHOD: ["RECORD_GLOBAL_METHOD", 0, 1],
    INTERNAL: ["RECORD_INTERNAL", 0],
    ERROR_CONSTRUCTOR: ["RECORD_ERROR", 0],
    NAMESPACE: ["RECORD_GLOBAL", 0],
    NUMBER_GLOBAL: ["RECORD_GLOBAL", 0],
    REALM_VALUE: ["RECORD_GLOBAL", 0],
    OPTIONAL_REALM_VALUE: ["RECORD_GLOBAL", 0],
    REALM_ACCESSOR: ["RECORD_GLOBAL", 0],
    ASYNC_CONSTRUCTOR: ["RECORD_ASYNC", 0],
    ASYNC_FUNCTION: ["RECORD_ASYNC", 0],
    TIMER_FUNCTION: ["RECORD_ASYNC", 0],
    ASYNC_VALUE: ["RECORD_ASYNC", 0],
    BUILTIN_MODULE: ([name, , mode]) => `RECORD_MODULE(${name}, ${mode}, "${name}")`,
    BUILTIN_MODULE_PATH: ["RECORD_MODULE", 0, 2, 3],
    BUILTIN_EXPORTS: (fields) => `RECORD_EXPORTS(${fields.join(", ")})`,
    include: ([file]) => file === "tsllvm_typed_array_intrinsics.def"
      ? project(typedArrays, {
        TYPED_ARRAY_INTRINSIC: ([name]) => `RECORD_CONSTRUCTOR(${name}, ${typedArrayEffects})`,
      })
      : [],
  }),
  ...project(intrinsicManifest, { ARRAY_METHOD: ["RECORD_ARRAY", 0, 1] }),
  ...project(typedArrays, {
    TYPED_ARRAY_INTRINSIC: ["RECORD_TYPED_ARRAY", 0, 1],
  }),
  ...project(join(runtimeAbi, "tsllvm_intl_units.def"), { TSLLVM_INTL_UNIT: ["RECORD_INTL_UNIT", 0] }),
  ...project(join(runtimeAbi, "tsllvm_ffi_types.def"), {
    FFI_TYPE: ["RECORD_FFI", 0, 1, 2],
    FFI_SCALAR: ["RECORD_FFI", 0, 1, 2],
    FFI_ALIAS: ["RECORD_FFI_ALIAS", 0, 1],
  }),
];
output(join(generated, "intrinsic_registry.rows"), intrinsicRows.join("\n") + "\n");

for (const [path, outputName, kinds] of [
  [join(runtimeAbi, "tsllvm_regexp_helpers.def"), "regexp_helpers.rows", /^REGEXP_(STEP|CHARACTER|OP|EXIT)$/],
  ["crates/tsllvm-backend/cpp/BackendAbi.def", "backend_abi.rows", /^(COMPILE_OPTION|COMPILE_FLAG|LINK_REQUIREMENT|ICU_ENTRY|PHASE_TIMING)$/],
] as const) {
  const projected = rows(path)
    .filter(({ kind }) => kinds.test(kind))
    .map(({ kind, fields }) => `${kind}(${fields.join(", ")})`);
  output(join(generated, outputName), projected.join("\n") + "\n");
}

// The frontend and RegExp crate can build without LLVM. Compare the source
// fingerprint before consuming their checked-in projections.
function fingerprint(paths: string[]) {
  let hash = 0x811c9dc5;
  for (const path of paths) {
    for (const byte of readFileSync(path)) {
      hash = Math.imul(hash ^ byte, 16777619) >>> 0;
    }
  }
  return hash.toString(16) + "\n";
}
output(join(generated, "declarations.fnv"), fingerprint([declarations]));

const dyn = join(cppInclude, "tsllvm/Dialect/Dyn");
const ods = dump("mlir-tblgen", ["-I", cppInclude, "-I", query("--includedir"),
  join(dyn, "DynOps.td")]);
const ops = ods["!instanceof"].Op.filter((name) => ods[name].opDialect.def === "Dyn_Dialect").sort();
const variants = ops.map((name) => {
  const variant = name.replace(/^Dyn_/, "").replace(/Op$/, "");
  return `    ${variant} => "dyn.${ods[name].opName}",`;
});
output(join(generated, "dyn_ops.rs"), `// Generated by mise run generate:declarations.
define_dyn_ops! {
${variants.join("\n")}
}
`);
output(join(generated, "dyn_ops.fnv"), fingerprint(
  readdirSync(dyn).filter((name) => name.endsWith(".td")).sort().map((name) => join(dyn, name)),
));
