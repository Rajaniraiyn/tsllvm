Error.stackTraceLimit = 0;
const value = { message: "nested" };
Error.captureStackTrace(value);
Error.prepareStackTrace = function (target, frames) {
  console.log(this === Error, target === value, frames.length);
  console.log(target.stack);
  return frames;
};
const saved = value.stack;
Error.prepareStackTrace = 0;
console.log(saved.length, value.stack === saved);
