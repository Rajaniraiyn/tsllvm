const originalResolve = Promise.resolve;
const originalThen = Promise.prototype.then;
Promise.resolve = function (value) {
  console.log("wrapped resolve", this === Promise);
  return originalResolve.call(this, value + 1);
};
Promise.prototype.then = function (fulfilled) {
  console.log("wrapped then");
  return originalThen.call(this, fulfilled);
};
Promise.resolve(5).then(value => console.log("promise", value));
Promise.resolve = originalResolve;
Promise.prototype.then = originalThen;

const OriginalAggregateError = AggregateError;
globalThis.AggregateError = function (errors, message) {
  return new OriginalAggregateError(errors, "wrapped " + message);
};
const error = AggregateError(["cause"], "failure");
console.log(error instanceof OriginalAggregateError, error.errors[0], error.message);
globalThis.AggregateError = OriginalAggregateError;

console.log(process.addListener === process.on, process.off === process.removeListener);
const originalTick = process.nextTick;
process.nextTick = function (callback) {
  console.log("wrapped tick");
  return originalTick(callback);
};
process.nextTick(() => console.log("tick"));
process.nextTick = originalTick;

const originalImmediate = setImmediate;
globalThis.setImmediate = function (callback) {
  console.log("wrapped immediate");
  return originalImmediate(callback);
};
const immediate = setImmediate(() => console.log("immediate"));
globalThis.setImmediate = originalImmediate;
const prototype = Object.getPrototypeOf(immediate);
const originalHasRef = prototype.hasRef;
prototype.hasRef = function () {
  console.log("wrapped hasRef");
  return originalHasRef.call(this);
};
console.log(immediate.hasRef());
prototype.hasRef = originalHasRef;
