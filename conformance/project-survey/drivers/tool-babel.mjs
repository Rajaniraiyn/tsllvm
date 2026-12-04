import { parseSync, transformSync } from "@babel/core";

const code = `const f = (a, b = 1) => ({ ...a, b });
class A { #x = 1; static y = 2; get x() { return this.#x; } }
for (const [k, v] of Object.entries({ p: 1 })) console.log(k ?? v);
`;
const rename = () => ({
  visitor: {
    Identifier(path) {
      if (path.node.name === "console") path.node.name = "logger";
    },
    NumericLiteral(path) {
      if (path.node.value === 1 && !path.node.extra?.seen) {
        path.node.extra = { ...path.node.extra, seen: true, raw: "0x1", rawValue: 1 };
      }
    },
  },
});
const out = transformSync(code, { configFile: false, babelrc: false, sourceType: "module", plugins: [rename] });
console.log(out.code);
console.log(parseSync(code, { configFile: false, babelrc: false }).program.body.map((n) => n.type).join(","));
