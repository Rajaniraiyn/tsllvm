// 😺
Error.stackTraceLimit = 2;
Error.prepareStackTrace = (_, frames) => frames;

function capture() {
  const target = {};
  /* 😺 */ Error.captureStackTrace(target);
  return target.stack;
}

for (const frame of capture()) {
  console.log(frame.getLineNumber(), frame.getColumnNumber(), frame.getPosition());
  console.log(frame.getEnclosingLineNumber(), frame.getEnclosingColumnNumber());
}
