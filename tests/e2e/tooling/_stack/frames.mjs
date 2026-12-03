function capture() {
  return new Error().stack;
}
const frames = capture().split("\n");
console.log(frames[1]);
console.log(frames[2]);
console.log(frames[2]);
Error.stackTraceLimit = 0;
console.log(new Error().stack.split("\n")[1]);
