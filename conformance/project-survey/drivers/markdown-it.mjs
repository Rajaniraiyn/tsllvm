import MarkdownIt from "markdown-it";
const md = new MarkdownIt({ linkify: true, typographer: true });
console.log(md.render(`# Hello\n\nVisit https://example.com -- "quotes" (c)\n\n1. a\n2. b\n\n| x | y |\n|---|---|\n| 1 | 2 |\n\n~~~\ncode\n~~~\n`));
console.log(md.parse("*a* _b_", {}).map((t) => t.type).join(","));
console.log(md.renderInline("**bold** `x`"));
