function show(pattern, inputs) {
  console.log(inputs.map(input => pattern.test(input)).join(" "));
}

const sequence = /^(?:ab|a)+[0-2]$/;
show(sequence, ["aba0", "ab2", "ab3", "", "a0", "aba0"]);
show(/^[\ud800-\udbff]$/, ["\ud800", "\udfff", "😀", "\udbff"]);
show(/^[\u{1f600}-\u{1f64f}]$/u, ["😀", "🙏", "\ud83d", "🐶"]);
show(/^[a-z]$/i, ["Z", "é", "[", ""]);
show(/(?<=[a-z])b$/, ["ab", "bb", "!b", "b"]);

function compile(source) {
  return new RegExp(source);
}
show(compile("^[a-f]$"), ["a", "f", "g", ""]);
