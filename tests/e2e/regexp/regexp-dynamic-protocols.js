function find(pattern) {
  console.log("a1 b2".match(pattern)[0]);
  console.log("a1 b2".search(pattern));
  console.log(Array.from("a1 b2".matchAll(pattern)).length);
}
find("[a-z]\\d");

const Native = RegExp;
function runProtocol(pattern, flags, input) {
  const rx = new Native(pattern, flags);
  const matchAll = rx[Symbol.matchAll](input);
  console.log(matchAll.next().value.groups.item, rx.lastIndex);
  console.log(rx[Symbol.match](input).join("|"), rx.lastIndex);
  console.log(rx[Symbol.replace](input, "<$<item>>"));
  console.log(rx[Symbol.split](input).join("|"));
}
runProtocol("(?<item>[a-z]\\d)", "g", "a1 b2");

function fromArguments(args) {
  return [new RegExp(...args).test("AA"), RegExp(...args).test("AA")];
}
console.log(fromArguments(["a+", "i"]).join("|"));

const snapshots = [];
const source = {
  [Symbol.match]: true,
  get source() {
    snapshots.push("source");
    return "a";
  },
  get flags() {
    snapshots.push("flags");
    return "i";
  },
};
console.log(new Native(source).test("A"), snapshots.join("|"));

function replaceBinding(value) {
  globalThis.RegExp = function (pattern) { this.pattern = pattern; };
  return value;
}
const before = new RegExp(replaceBinding("a+"));
console.log(before.test("aaa"), new RegExp("other").pattern);
console.log(Native("b+").test("bb"));
