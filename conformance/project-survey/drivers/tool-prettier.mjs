import * as prettier from "prettier/standalone";
import * as babel from "prettier/plugins/babel";
import * as estree from "prettier/plugins/estree";
import * as markdown from "prettier/plugins/markdown";

async function main() {
  console.log(await prettier.format("const a={b:1,c:[1,2,3]};function f(x){return x?.y??'z'}\nclass K{static #p=1;m(){return K.#p}}", { parser: "babel", plugins: [babel, estree] }));
  console.log(await prettier.format("# Title\n* a\n* b\n\nsome   *text*", { parser: "markdown", plugins: [markdown] }));
  console.log(await prettier.format("let x = {a:1}", { parser: "babel", plugins: [babel, estree], semi: false, singleQuote: true, tabWidth: 4 }));
}
main();
