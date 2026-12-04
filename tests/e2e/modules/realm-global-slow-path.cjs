// Dynamic global lookups go through the realm global, while the built-in
// calls in the same program keep their compiled paths until replaced.
const root = Function("return this")();
console.log(root === globalThis, global === globalThis, typeof root.Math.max);

global.counter = 1;
counter += 1;
console.log(global.counter, globalThis.counter, root.counter);

const keys = ["JSON", "Math", "console", "missing" + process.argv.length];
for (const key of keys) console.log(key.slice(0, 7), typeof globalThis[key]);

globalThis["late" + "Binding"] = { value: 3 };
console.log(lateBinding.value, Object.keys(globalThis).includes("lateBinding"));
console.log(delete globalThis.lateBinding, typeof lateBinding);

console.log(JSON.stringify({ list: [1, 2], nested: { ok: true } }));
console.log(Math.max(1, 5, 3), Math.round(2.5));

const specifiers = ["path", "util"];
for (const specifier of specifiers) {
  const loaded = require(specifier);
  console.log(specifier, loaded === require(specifier), typeof loaded);
}
console.log(require("path").posix.join("a", "b"), require("util").format("%s=%d", "n", 4));

const original = { stringify: JSON.stringify, log: console.log };
root[keys[0]] = { stringify: (value) => "replaced " + typeof value };
console.log(JSON.stringify({}));
globalThis.JSON = { stringify: original.stringify };
globalThis[keys[2]].log = (...args) => original.log("wrapped:", ...args);
console.log("after", 1);
console.log = original.log;
console.log(JSON.stringify([global.counter]));
