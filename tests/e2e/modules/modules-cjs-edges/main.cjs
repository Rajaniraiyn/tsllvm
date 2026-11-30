const a = require("./a.cjs");
const b = require("./b.cjs");
const aRecord = require.cache[__dirname + "/a.cjs"];
const bRecord = require.cache[__dirname + "/b.cjs"];
console.log(module.parent === null, aRecord.parent === module, bRecord.parent === aRecord);
console.log(module.children.length, aRecord.children[0] === bRecord, bRecord.children[0] === aRecord);
console.log(a.phase, b.observed, b.cycle === a, aRecord.loaded, bRecord.loaded);
console.log(module.paths[0] === __dirname + "/node_modules");

const parent = Object.getOwnPropertyDescriptor(Object.getPrototypeOf(module), "parent");
console.log(parent.enumerable, parent.configurable, parent.get.name, parent.set.name);
aRecord.parent = "replacement";
console.log(aRecord.parent);

for (let i = 0; i < 2; i++) {
  try {
    require("./failure.cjs");
  } catch {
    console.log("children after failure", module.children.length);
  }
}
