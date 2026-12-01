try {
  require("./forward.mjs");
} catch (error) {
  console.log(error.name, error.code,
    error.message === "Cannot import CommonJS Module ./main.cjs in a cycle. (from " +
      __dirname + "/forward.mjs)");
}

const reverse = require("./reverse.mjs");
console.log(reverse.value, reverse === require("./reverse.mjs"));

console.log(require("./dynamic.mjs").value);
