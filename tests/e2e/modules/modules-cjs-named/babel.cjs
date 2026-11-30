var source = require("./left.cjs");

Object.keys(source).forEach(function (key) {
  if (key === "default" || key === "__esModule") return;
  if (key in exports && exports[key] === source[key]) return;
  Object.defineProperty(exports, key, {
    enumerable: true,
    get: function () { return source[key]; }
  });
});
