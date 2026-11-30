const key = require.resolve("./namespace.mjs");
const first = require("./namespace.mjs");
const record = require.cache[key];
console.log(record.exports === first, record.loaded, record.parent === module);
console.log(first.value, first.default, first.__esModule);

delete require.cache[key];
console.log(require("./namespace.mjs") === first, require.cache[key] !== record);
require.cache[key] = { exports: "cached override", loaded: true };
console.log(require("./namespace.mjs"));

const customKey = require.resolve("./custom.mjs");
const custom = require("./custom.mjs");
console.log(custom.name, require.cache[customKey].exports === custom);

require.cache.console = { exports: "cached builtin", loaded: true };
console.log(require("console"), typeof require("node:console").log);

const asyncKey = require.resolve("./async.mjs");
try {
  require("./async.mjs");
} catch (error) {
  console.log(error.code, Object.hasOwn(require.cache, asyncKey));
  console.log(error.message);
  console.log(error.requireStack.length, error.requireStack[0] === __filename);
  console.log(Object.getOwnPropertyDescriptor(error, "requireStack").enumerable);
}
