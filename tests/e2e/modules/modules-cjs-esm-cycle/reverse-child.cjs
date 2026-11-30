try {
  require("./reverse.mjs");
} catch (error) {
  console.log(error.name, error.code, error.message ===
    "Cannot require() ES Module " + __dirname + "/reverse.mjs in a cycle. (from " +
    __dirname + "/main.cjs)");
}
