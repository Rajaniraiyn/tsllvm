import * as acorn from "acorn";
import * as walk from "acorn-walk";
const code = `
import fs from "node:fs";
export async function* gen(a, { b = 1, ...rest } = {}) { for await (const x of a) yield x?.y ?? b; }
class A extends B { #p = 1; static { this.q = 2; } get v() { return this.#p; } }
const re = /a(?<n>b)+/gu, t = tag\`x\${1}y\`;
`;
const ast = acorn.parse(code, { ecmaVersion: "latest", sourceType: "module", locations: true });
const counts = {};
walk.full(ast, (node) => { counts[node.type] = (counts[node.type] ?? 0) + 1; });
console.log(Object.entries(counts).sort().map(([k, v]) => `${k}=${v}`).join(" "));
console.log(ast.body.length, ast.end, ast.body[1].loc.start.line);
try { acorn.parse("let let = 1", { ecmaVersion: 2022 }); } catch (e) { console.log(e.name, e.message); }
const tokens = [...acorn.tokenizer("a + b * 3", { ecmaVersion: 2022 })].map((t) => t.type.label);
console.log(tokens.join(" "));
