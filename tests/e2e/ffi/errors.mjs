import { dlopen } from "node:ffi";

function report(operation) {
  try {
    operation();
  } catch (error) {
    console.log(error.name, error.code, error.message);
  }
}

const { lib } = dlopen(null);
const prototype = Object.getPrototypeOf(lib);
const close = prototype.close;
let closes = 0;
let published = 0;
prototype.close = function () {
  ++closes;
  published += Object.keys(this.functions).length + Object.keys(this.symbols).length;
  close.call(this);
};

report(() => dlopen(null, { abs: { arguments: ["void"], return: "int32" } }));
report(() => dlopen(null, { abs: { arguments: ["bad"], return: "unrecognized" } }));
report(() => dlopen(null, { abs: { arguments: 1, return: "int32" } }));
report(() => dlopen(null, { abs: { arguments: ["int32"], return: 1 } }));
report(() => dlopen(null, { abs: 1 }));
report(() => dlopen(null, {
  abs: { arguments: ["int32"], return: "int32" },
  labs: { arguments: ["bad"], return: "int64" },
}));
report(() => dlopen(null, null));
report(() => dlopen(123, { abs: { arguments: [], return: "unrecognized" } }));
console.log(closes, published);

prototype.close = function () {
  close.call(this);
  throw new Error("replaced close failure");
};
report(() => dlopen(null, { abs: { arguments: [], return: "unrecognized" } }));
prototype.close = close;
lib.close();
