// Embedded by tsllvm. The SDK starts the native tsrs checker in a child process.
import { existsSync, readFileSync, realpathSync } from "node:fs";
import { createRequire } from "node:module";
import { delimiter, dirname, join, resolve } from "node:path";
import { pathToFileURL } from "node:url";

function findSdk() {
  for (const dir of (process.env.PATH ?? "").split(delimiter)) {
    const bin = resolve(dir, process.platform === "win32" ? "tsrs.cmd" : "tsrs");
    if (!existsSync(bin)) continue;
    for (const base of [dirname(realpathSync(bin)), dirname(bin)]) {
      const require = createRequire(join(base, "tsllvm.cjs"));
      try {
        const sdk = require.resolve("tsrs/async");
        const ast = require.resolve("tsrs/ast");
        return { sdk: pathToFileURL(sdk).href, ast: pathToFileURL(ast).href };
      } catch {
        // A shim may be earlier in PATH than the package installation.
      }
    }
  }
}

const modules = findSdk();
if (!modules) process.exit(1);
const file = process.argv[1]!;
const source = readFileSync(0, "utf8");
const [{ API, TypeFlags, SignatureKind }, { ScriptTarget, SyntaxKind }] = await Promise.all([
  import(modules.sdk),
  import(modules.ast),
]);

// The async SDK lets the deadline fire even if the native server stops replying.
const deadline = setTimeout(() => process.exit(1), 10_000);
const api = new API({ cwd: dirname(file) });
try {
  const program = await api.createProgram([file], {
    allowJs: true,
    checkJs: true,
    noEmit: true,
    strict: true,
    target: ScriptTarget.ESNext,
    types: [],
  });
  const tree = await program.getSourceFile(file);
  if (!tree || tree.text !== source) process.exitCode = 1;
  else {
    const nodes: (typeof tree)[] = [];
    function visit(node: typeof tree) {
      if (node.kind === SyntaxKind.Identifier || node.kind === SyntaxKind.CallExpression) nodes.push(node);
      node.forEachChild(visit);
    }
    visit(tree);
    const checker = program.getProject().checker;
    const types = await checker.getTypeAtLocation(nodes);
    const entries = [];
    const objectKinds = new Map();
    for (const [i, node] of nodes.entries()) {
      const type = types[i];
      const flags = type.flags;
      let hint = "any";
      if (flags & TypeFlags.NumberLike) {
        hint = flags & TypeFlags.NumberLiteral && Number.isSafeInteger(type.value) ? "int_like" : "number";
      } else if (flags & TypeFlags.StringLike) hint = "string";
      else if (flags & TypeFlags.BooleanLike) hint = "boolean";
      else if (flags & TypeFlags.BigIntLike) hint = "bigint";
      else if (flags & TypeFlags.Object) {
        hint = objectKinds.get(type);
        if (!hint) {
          const signatures = await checker.getSignaturesOfType(type, SignatureKind.Call);
          hint = signatures.length ? "function" : "object";
          objectKinds.set(type, hint);
        }
      }
      entries.push({ start: node.getStart(tree), end: node.end, hint });
    }

    // TS's SDK offsets are UTF-16. Convert in source order so each byte is
    // counted once, even when outer call spans enclose inner identifier spans.
    const positions = [...new Set(entries.flatMap(({ start, end }) => [start, end]))].sort((a, b) => a - b);
    const utf8 = new Map<number, number>();
    let previous = 0;
    let bytes = 0;
    for (const position of positions) {
      bytes += Buffer.byteLength(source.slice(previous, position));
      utf8.set(position, bytes);
      previous = position;
    }
    process.stdout.write(JSON.stringify({
      file,
      spans: entries.map(({ start, end, hint }) => [utf8.get(start), utf8.get(end), hint]),
    }));
  }
} finally {
  await api.close();
  clearTimeout(deadline);
}
