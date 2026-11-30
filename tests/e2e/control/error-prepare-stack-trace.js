const format = Error.prepareStackTrace;
const property = Object.getOwnPropertyDescriptor(Error, "prepareStackTrace");
console.log(format.name, format.length, property.writable, property.enumerable, property.configurable);
console.log(TypeError.prepareStackTrace === format);
console.log(format.toString());
console.log(format({}, []));
console.log(format({ name: "Custom", message: "detail" }, ["first", null, {
  toString() {
    return "last";
  },
}]));

let reads = 0;
const trace = {
  get length() {
    reads++;
    return 1;
  },
  0: "array-like",
};
console.log(format({}, trace), reads);
console.log(Object.getPrototypeOf(new format({}, [])) === format.prototype);

Error.prepareStackTrace = function custom() { return "replaced"; };
console.log(Error.prepareStackTrace(), format({}, []));
