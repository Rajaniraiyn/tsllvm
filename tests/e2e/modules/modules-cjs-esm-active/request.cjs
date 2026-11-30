try {
  require("./main.mjs");
} catch (error) {
  console.log(error.name, error.code,
    error.message.startsWith("Cannot require() ES Module " + __dirname +
      "/main.mjs in a cycle. (from " + __filename + ")"),
    error.message.includes("invariants mandated by the ECMAScript specification"));
}
