Error.stackTraceLimit = 2;
Error.prepareStackTrace = (_, frames) => frames;

async function capture(fail) {
  await 0;
  const error = new Error();
  if (fail) throw error;
  return error.stack;
}

function print(frames) {
  const frame = frames[1];
  console.log(frame.toString(), frame.isPromiseAll(), frame.getPromiseIndex());
  console.log(frame.getFunctionName(), frame.getTypeName(), frame.getFileName());
}

const all = await Promise.all([0, capture(false)]);
print(all[1]);
const settled = await Promise.allSettled([capture(false)]);
print(settled[0].value);
try {
  await Promise.any([capture(true)]);
} catch (error) {
  print(error.errors[0].stack);
}
