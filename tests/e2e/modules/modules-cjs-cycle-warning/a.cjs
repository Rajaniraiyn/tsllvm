exports.ready = false;
require("./b.cjs");
exports.ready = true;
console.log("still evaluating", Object.getPrototypeOf(exports) !== Object.prototype);
