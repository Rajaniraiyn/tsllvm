import { minimatch, Minimatch } from "minimatch";
const files = ["src/a.ts", "src/b/c.js", "test/a.test.ts", ".hidden/x.ts", "README.md", "src/d.d.ts"];
for (const pattern of ["**/*.ts", "src/**/*.{js,ts}", "!**/*.d.ts", "*.md", "**/.hidden/**"]) {
  console.log(pattern, files.filter((f) => minimatch(f, pattern, { dot: pattern.includes(".hidden") })).join(" "));
}
const mm = new Minimatch("src/**/!(*.d).ts");
console.log(mm.makeRe().source.length > 0, mm.match("src/x.ts"), mm.match("src/x.d.ts"));
console.log(minimatch.braceExpand("a{1..3}{b,c}").join(" "));
