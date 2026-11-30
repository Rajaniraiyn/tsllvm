function matchWith(method, pattern) {
  return "a1 b2"[method](pattern)[0];
}
console.log(matchWith("match", "[a-z]\\d"));

function fromGlobal(binding, pattern, flags) {
  const Constructor = globalThis[binding];
  return new Constructor(pattern, flags);
}
const rx = fromGlobal("RegExp", "(?<word>a+)", "di");
console.log(rx.exec("xAAA").indices.groups.word.join("|"));

const Native = /./.constructor;
console.log(Native("b+", "i").test("BB"));

for (const operation of [
  () => matchWith("match", "["),
  () => fromGlobal("RegExp", "[", ""),
]) {
  try {
    operation();
  } catch (error) {
    console.log(error.name, error.message);
  }
}
