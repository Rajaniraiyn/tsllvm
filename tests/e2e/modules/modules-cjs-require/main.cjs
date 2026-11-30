const load = require;
const mod = module;
const forwarded = mod.require;

function run(first) {
  const stem = first ? "first" : "second";
  const specifier = `./${stem}.cjs`;
  return load(specifier, console.log("arguments", stem));
}

console.log("before");
console.log(run(false));
console.log(run(true));
console.log(run(false));
console.log(mod.require("./method.cjs"));
console.log(forwarded.call(mod, "./forwarded.cjs"));
