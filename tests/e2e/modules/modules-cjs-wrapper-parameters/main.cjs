var require, module, exports, __filename, __dirname;

const load = require;
console.log(module.exports === exports, __filename === module.filename, __dirname === module.path);
exports.initial = 3;
var require = () => "replacement";
console.log(require("./peer.cjs"), load("./peer.cjs"), module.require("./peer.cjs"));
console.log(module.exports.initial);
