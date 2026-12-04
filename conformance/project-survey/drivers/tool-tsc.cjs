const ts = require("typescript");
const fs = require("node:fs");
const source = `interface Person { name: string; age: number }
export function greet(p: Person): string { return "hi " + p.name.toUpperCase(); }
const bad: number = "x";
export enum Color { Red, Green = 4 }
export class Box<T> { constructor(private value: T) {} get(): T { return this.value; } }
greet({ name: "ada" });
`;
console.log(ts.transpileModule(source, { compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2020 } }).outputText);
fs.writeFileSync("input.ts", source);
const program = ts.createProgram(["input.ts"], { noEmit: true, strict: true, target: ts.ScriptTarget.ES2020, lib: ["lib.es2020.d.ts"], types: [] });
for (const d of ts.getPreEmitDiagnostics(program)) {
  const { line, character } = d.file.getLineAndCharacterOfPosition(d.start);
  console.log(`${line + 1}:${character + 1} TS${d.code} ${ts.flattenDiagnosticMessageText(d.messageText, "\n")}`);
}
console.log(ts.version);
