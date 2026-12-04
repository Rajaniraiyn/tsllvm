import { rollup } from "rollup";

const modules = {
  "main.js": "import { a } from './a.js';\nimport b from './b.js';\nconsole.log(a + b);\n",
  "a.js": "export const a = 1;\nexport const unused = 2;\n",
  "b.js": "import { a } from './a.js';\nexport default 40 + a;\n",
};
const virtual = {
  name: "virtual",
  resolveId(id) {
    const key = id.replace(/^\.\//, "");
    return key in modules ? key : null;
  },
  load(id) {
    return modules[id] ?? null;
  },
};
async function main() {
  const bundle = await rollup({ input: "main.js", plugins: [virtual] });
  for (const format of ["es", "cjs", "iife"]) {
    const { output } = await bundle.generate({ format, name: "survey" });
    console.log(`// ${format}\n${output[0].code}`);
  }
  await bundle.close();
}
main();
