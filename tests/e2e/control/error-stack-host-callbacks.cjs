Error.prepareStackTrace = (_, frames) => JSON.stringify(frames.map(frame => [
  frame.getFunctionName(), frame.getMethodName(), frame.getTypeName(), frame.toString(),
]));
process.nextTick(() => { console.log(new Error("tick").stack); });
setImmediate(function named() { console.log(new Error("immediate").stack); });
