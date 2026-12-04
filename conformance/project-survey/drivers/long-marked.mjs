import { marked } from "marked";
const scale = Number(process.argv[2] ?? 1);
let total = 0;
for (let i = 0; i < 1500 * scale; i++) {
  const md = `# Doc ${i}\n\n${"Paragraph with *emphasis* and `code` " + i}\n\n- a ${i}\n- b ${i % 7}\n\n| x | y |\n|---|---|\n| ${i} | ${i * 2} |\n\n> quote ${i}\n`;
  total += marked.parse(md).length;
}
console.log("rendered", 1500 * scale, "documents", total, "bytes");
