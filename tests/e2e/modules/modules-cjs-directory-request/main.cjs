console.log(require("./folder#literal"));
console.log(require("./folder#literal/."));
console.log(require("./folder#literal/"));
console.log(require("./missing#directory/../folder#literal/."));

try {
  require("./file/.");
} catch (error) {
  console.log(error.code, error.message.startsWith("Cannot find module './file/.'"));
}
try {
  require.resolve("./folder#literal.js/");
} catch (error) {
  console.log(error.code, error.message.startsWith("Cannot find module './folder#literal.js/'"));
}
