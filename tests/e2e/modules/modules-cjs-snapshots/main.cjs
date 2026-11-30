const original = require("./replace.cjs");
original.replace();
const replacement = require("./replace.cjs");

import("./replace.cjs").then(namespace => {
  console.log(namespace.default === original, namespace["module.exports"] === original);
  console.log(namespace.value, replacement.value);
  return import("./failure.cjs");
}).catch(first => {
  try {
    require("./failure.cjs");
  } catch (retry) {
    console.log("require retried", first !== retry, retry.value);
  }
  return import("./failure.cjs").catch(second => {
    console.log("import retained error", first === second, second.value);
  });
});
