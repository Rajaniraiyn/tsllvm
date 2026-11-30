const resolve = require["resolve"];
const filename = resolve("./values");
console.log(filename === __dirname + "/values.js", Object.hasOwn(require.cache, filename));
const first = require("./values");
console.log(require.cache[filename].exports === first);
delete require.cache[resolve("./values.js", { paths: undefined })];
console.log(require("./values") !== first);
console.log(resolve("console"), resolve("node:console"));
console.log(resolve("./opaque.node") === __dirname + "/opaque.node");

try {
  resolve(undefined);
} catch (error) {
  console.log(error.code, error.message.includes('"request"'));
}
try {
  resolve("");
} catch (error) {
  console.log(error.code, error.message.includes("Cannot find module ''"));
}
try {
  resolve("./missing");
} catch (error) {
  console.log(error.code, error.message.includes("./missing"));
}
