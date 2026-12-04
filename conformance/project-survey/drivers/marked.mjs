import { marked } from "marked";
const md = `# Title

Some *emphasis*, **strong**, \`code\` and a [link](https://example.com).

- one
- two
  - nested

| a | b |
|---|---|
| 1 | 2 |

\`\`\`js
console.log("x");
\`\`\`

> quote
`;
console.log(marked.parse(md));
console.log(marked.lexer("## h2\n\ntext").map((t) => t.type).join(","));
