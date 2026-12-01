const matcher = /^(?:ab|a)+b(?:[0-9]+)?$/;
for (const count of [3, 96, 256]) {
  const prefix = "aba".repeat(count);
  console.log(matcher.test(prefix + "b42"), matcher.test(prefix + "b?"));
}

const captured = /^((?:ab|a)+)b$/dg;
const input = "aba".repeat(96) + "b";
const match = captured.exec(input);
console.log(match[1].length, match.indices[1].join(","), captured.lastIndex);
console.log(captured.exec(input), captured.lastIndex);

// Reject the first candidate and reuse memoized choices at later offsets.
const search = /(?:ab|a)+bc/;
console.log(search.exec("aba?ababc").index);
