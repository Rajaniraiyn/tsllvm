function compile(pattern, flags) {
  return new RegExp(pattern, flags);
}
const pattern = "^(?<word>a.b)$";
const flags = "yusmigd";
const input = "A\nB\na🐈b";
const first = compile(pattern, flags);
const second = compile(pattern, flags);
const match = first.exec(input);
console.log(first.flags, match.groups.word === "A\nB", match.indices.groups.word[1], first.lastIndex);
console.log(first === second, second.lastIndex);
first.lastIndex = 4;
console.log(first.exec(input).groups.word, first.lastIndex);
console.log(first.test(input), first.lastIndex);

function call(pattern, flags) {
  return RegExp(pattern, flags);
}
const set = call("[[a-z]--[q]]+", "v");
console.log(set.source, set.unicodeSets, set.exec("qabc")[0]);
const original = call("a", "g");
original.lastIndex = 3;
console.log(call(original, undefined) === original, compile(original, undefined).lastIndex);
console.log(call(original, "i").test("A"));
console.log(compile(42, undefined).test("42"));
try {
  compile("(", "ig");
} catch (error) {
  console.log(error.name, error.message);
}
try {
  compile("x", "uv");
} catch (error) {
  console.log(error.name, error.message);
}
