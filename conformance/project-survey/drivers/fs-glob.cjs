const fg = require("fast-glob");
const fs = require("node:fs");
const path = require("node:path");
const root = path.join(process.cwd(), "tree");
fs.rmSync(root, { recursive: true, force: true });
for (let i = 0; i < 5; i++) {
  for (let j = 0; j < 20; j++) {
    const dir = path.join(root, `d${i}`, `s${j % 4}`);
    fs.mkdirSync(dir, { recursive: true });
    fs.writeFileSync(path.join(dir, `f${j}.${j % 3 ? "js" : "md"}`), "line\n".repeat(i + j));
  }
}
const files = fg.sync("**/*.js", { cwd: root }).sort();
let lines = 0;
for (const f of files) lines += fs.readFileSync(path.join(root, f), "utf8").split("\n").length - 1;
console.log(files.length, lines, files.slice(0, 3).join(" "));
const sizes = fg.sync("d0/**", { cwd: root, stats: true }).map((e) => e.stats.size).reduce((a, b) => a + b, 0);
console.log("d0 bytes", sizes, fg.sync(["**/s1/*.md", "!d4/**"], { cwd: root }).sort().join(" "));
fg("**/f1?.js", { cwd: root, onlyFiles: true }).then((list) => {
  console.log("async", list.sort().join(" "));
  fs.rmSync(root, { recursive: true, force: true });
});
