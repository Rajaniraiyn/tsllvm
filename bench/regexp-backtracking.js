// Backtracking patterns with many capture, counter and lookaround registers,
// taken from marked's inline and table rules and run on inputs marked passes
// them. The patterns are built at run time, as marked builds them.
const sources = [
  ["^(?:[A-Za-z0-9.+-]+(?=@)|[^a-zA-Z0-9](?=(?:mailto|xmpp):)|(`+|~+|[^`~])(?:(?=[`~])|(?= {2,}\\n)|(?=[a-zA-Z0-9.!#$%&'*+\\/=?_`{\\|}~-]+@)|[\\s\\S]*?(?:(?=[\\\\<!\\[`*~_]|\\b_|[hH][tT][tT][pP][sS]?|[fF][tT][pP]:\\/\\/|(?<![^\\s*_~(])www\\.|$)|[^ ](?= {2,}\\n)|[^a-zA-Z0-9](?=(?:mailto|xmpp):)|[^a-zA-Z0-9.!#$%&'*+\\/=?_`{\\|}~-](?=[a-zA-Z0-9.!#$%&'*+\\/=?_`{\\|}~-]+@))))", ""],
  ["\\[(?:[^\\[\\]`]|(?<a>`+)[^`]+\\k<a>(?!`))*?\\]\\((?:\\\\[\\s\\S]|[^\\\\\\(\\)]|\\((?:\\\\[\\s\\S]|[^\\\\\\(\\)])*\\))*\\)|(?<!`)()(?<b>`+)[^`]+\\k<b>(?!`)|<(?! )[^<>]*?>", "g"],
  ["^ *([^\\n ].*)\\n {0,3}((?:\\| *)?:?-+:? *(?:\\| *:?-+:? *)*(?:\\| *)?)(?:\\n|$)", ""],
];
const patterns = sources.map(([source, flags]) => new RegExp(source, flags));
const inputs = [
  ["Paragraph with *emphasis* and `code` 100", "Paragraph with *emphasis* and `code` 101", "Paragraph with *emphasis* and `code` 102", "Paragraph with *emphasis* and `code` 103"],
  ["Paragraph with *emphasis* and `code` 100", "Paragraph with *emphasis* and `code` 101", "Paragraph with *emphasis* and `code` 102", "Paragraph with *emphasis* and `code` 103"],
  ["Paragraph with *emphasis* and `code` 100\n\n- a 100\n- b 2\n\n| x | y |\n|---|---|\n| 100 | 200 |\n\n> quote 100\n", "Paragraph with *emphasis* and `code` 101\n\n- a 101\n- b 3\n\n| x | y |\n|---|---|\n| 101 | 202 |\n\n> quote 101\n", "Paragraph with *emphasis* and `code` 102\n\n- a 102\n- b 4\n\n| x | y |\n|---|---|\n| 102 | 204 |\n\n> quote 102\n", "Paragraph with *emphasis* and `code` 103\n\n- a 103\n- b 5\n\n| x | y |\n|---|---|\n| 103 | 206 |\n\n> quote 103\n"],
];
let checksum = 0;
for (let round = 0; round < 4000; round++) {
  for (let p = 0; p < patterns.length; p++) {
    const regexp = patterns[p];
    for (const input of inputs[p]) {
      regexp.lastIndex = 0;
      const match = regexp.exec(input);
      checksum = (checksum + (match ? match[0].length + match.length * 7 + match.index : 1)) % 1_000_000_007;
    }
  }
}
console.log(checksum);
