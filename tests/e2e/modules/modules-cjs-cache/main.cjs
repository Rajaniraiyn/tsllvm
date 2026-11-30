const cache = require.cache;
const first = require("./entry.cjs");
const key = __dirname + "/entry.cjs";
const record = cache[key];
console.log(Object.getPrototypeOf(cache) === null, cache[__filename] === module);
console.log(record.exports === first, record.loaded, first.cache === cache);
console.log(first.main === require.main, require.main === module);

const saved = module.require;
module.require = function (name) {
  console.log("lookup", name, this === module);
  return saved.call(this, name);
};
console.log(require("./entry.cjs") === first);
module.require = saved;

cache[key] = { loaded: true, exports: "injected" };
console.log(require("./entry.cjs"));
delete cache[key];
const second = require("./entry.cjs");
console.log(second !== first, cache[key] !== record, record.loaded);

require.cache = {};
console.log(require("./entry.cjs") === second, require.cache !== cache);
const load = require;
require = function () { return "rebound"; };
console.log(require("./entry.cjs"), load("./entry.cjs") === second);

const failure = __dirname + "/failing.cjs";
for (let i = 0; i < 2; i++) {
  try {
    load("./failing.cjs");
  } catch {
    console.log(Object.hasOwn(cache, failure));
  }
}
if (false) require("./failing.cjs");
