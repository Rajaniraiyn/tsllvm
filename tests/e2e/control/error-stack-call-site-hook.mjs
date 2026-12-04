Error.stackTraceLimit = 1;
function capture(target) {
  Error.captureStackTrace(target);
}
const first = {};
capture(first);
Error.prepareStackTrace = (_, frames) => {
  const frame = frames[0];
  console.log(frame.getFunctionName(), frame.getLineNumber(), frame.getColumnNumber());
  console.log(frame.getFileName(), frame.isAsync(), frame.isConstructor());
  console.log(frame.toString());
  return frames;
};
const frames = first.stack;
console.log(frames === first.stack);
Object.getPrototypeOf(frames[0])[Symbol.toPrimitive] = () => "custom frame";
Error.prepareStackTrace = undefined;
const second = {};
capture(second);
console.log(second.stack);
