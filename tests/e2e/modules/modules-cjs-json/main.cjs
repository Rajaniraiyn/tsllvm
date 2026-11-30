JSON.parse = () => { throw "patched JSON.parse"; };

const data = require("fixture-json");
const same = require("./node_modules/fixture-json/data.json");
console.log(data === same, data.name, data.duplicate, data.text.charCodeAt(0));
console.log(Object.hasOwn(data, "__proto__"), data.__proto__.own, Object.getPrototypeOf(data) === Object.prototype);
console.log(require("fixture-main"), require("fixture-index"));
console.log(require.cache[__dirname + "/node_modules/fixture-json/data.json"].exports === data);

for (let i = 0; i < 2; i++) {
  try {
    require("./malformed.json");
  } catch (error) {
    console.log(error.name, error.message.startsWith(__dirname + "/malformed.json: "));
  }
}

for (const resolve of [false, true]) {
  try {
    if (resolve) require.resolve("fixture-json/other.json");
    else require("fixture-json/other.json");
  } catch (error) {
    console.log(error.code, error.message, "requireStack" in error);
  }
}

require("./node_modules/fixture-json/self-path.cjs");
