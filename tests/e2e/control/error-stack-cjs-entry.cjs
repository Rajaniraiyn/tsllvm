console.log(new Error("entry").stack);
Error.prepareStackTrace = (_, frames) => JSON.stringify(frames.map(frame => [
  frame.getFunctionName(), frame.getMethodName(), frame.getTypeName(),
  frame.getPosition(), frame.getEnclosingLineNumber(), frame.getEnclosingColumnNumber(),
  frame.isToplevel(), frame.isNative(), frame.toString(),
]));
console.log(new Error().stack);
