const key = require.resolve("./target.cjs");
const record = require.cache[key];
console.log("linked", !!record, record.loaded, record.parent);
record.exports = { seed: 41 };
console.log("required", require("./target.cjs").ready, require.cache[key] === record);

require.cache[require.resolve("./primitive.cjs")].exports = "written before evaluation";
