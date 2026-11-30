// difftest: compare-stderr
const original = console.log;
const observed = console;
const detached = observed.log;
detached("detached");
original("identity", console === observed, detached === original, original !== observed.info);

function render(text) {
  console.log("render", text);
}

render("before");
try {
  console.log = (prefix, text) => original("[ui] " + prefix, text);
  render("wrapped");
} finally {
  console.log = original;
}

function patch() {
  observed.log = text => original("next", text);
  return "current";
}
console.log(patch());
console.log("later");
delete observed.log;
original("deleted", typeof console.log);
try {
  console.log("missing");
} catch (error) {
  original(error.name);
}
observed.log = original;
render("restored");

function group(label) {
  const begin = observed.group;
  begin(label);
}
group("group");
console.log("indented");
observed.groupEnd();

globalThis.console = { log(text) { original("replacement", text); } };
console.log("global binding");
globalThis.console = observed;
console.log("same object again");
