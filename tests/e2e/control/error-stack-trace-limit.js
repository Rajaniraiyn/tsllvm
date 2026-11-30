const error = Error;
const initial = Object.getOwnPropertyDescriptor(error, "stackTraceLimit");
console.log(initial.value, initial.writable, initial.enumerable, initial.configurable);
console.log(TypeError.stackTraceLimit);

error.stackTraceLimit = 3;
TypeError.stackTraceLimit = 2;
console.log(error.stackTraceLimit, TypeError.stackTraceLimit, RangeError.stackTraceLimit);
delete TypeError.stackTraceLimit;
console.log(TypeError.stackTraceLimit);

Object.defineProperty(error, "stackTraceLimit", {
  configurable: true,
  get() {
    return 4;
  },
});
console.log(error.stackTraceLimit, TypeError.stackTraceLimit);
delete error.stackTraceLimit;
console.log("stackTraceLimit" in error, "stackTraceLimit" in TypeError);
