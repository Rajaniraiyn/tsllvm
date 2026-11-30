const partial = require("./a.cjs");
console.log("partial", partial.ready, partial.__esModule, partial.missing);
console.log("descriptor", Object.getOwnPropertyDescriptor(Object.getPrototypeOf(partial), "other"));
