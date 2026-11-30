const ignore = require("./index.js");

const rules = ignore().add([
  "/build/",
  "*.log",
  "!keep.log",
  "assets/**/generated?.svg",
  "\\#notes",
]);
const paths = [
  "build/index.js",
  "packages/build/index.js",
  "var/error.log",
  "var/keep.log",
  "assets/icons/generated1.svg",
  "assets/generated12.svg",
  "#notes",
  "src/index.js",
];
console.log(JSON.stringify(rules.filter(paths)));
console.log(JSON.stringify(rules.test("var/keep.log")));
