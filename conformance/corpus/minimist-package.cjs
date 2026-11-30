const parse = require("minimist");
const key = require.resolve("minimist");
console.log(require.cache[key].exports === parse);
console.log(JSON.stringify(parse(["--name", "Ada", "-n", "2", "--no-color", "notes.txt"])));
