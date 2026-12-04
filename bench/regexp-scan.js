// Unanchored searches over Markdown-like text where few positions can start a
// match. The patterns are built at run time, as libraries such as marked do.
const sources = ["[&<>\"']", "\\[([^\\]]*)\\]\\(([^)\\s]*)\\)", "\\*\\*([^*]+)\\*\\*", "`([^`]+)`", "https?://[^\\s)]+"];
const patterns = sources.map((source) => new RegExp(source, "g"));
const escape = new RegExp(sources[0]);
let text = "";
for (let i = 0; i < 40; i++)
  text += "Plain paragraph text with **strong words** and a [link " + i + "](https://example.com/" + i + ") in it, plus `code` here.\n";
const quiet = text.replace(/[&<>"']/g, "");
let checksum = 0;
for (let round = 0; round < 5000; round++) {
  for (const pattern of patterns) {
    pattern.lastIndex = 0;
    let match;
    while ((match = pattern.exec(text)) !== null) checksum += match.index & 7;
  }
  if (escape.test(quiet)) checksum++;
}
console.log(checksum);
