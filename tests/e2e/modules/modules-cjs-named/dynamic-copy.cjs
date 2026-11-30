var source = require("./left.cjs");

Object.keys(source).forEach(function (key) {
  exports[key] = source[key];
});
