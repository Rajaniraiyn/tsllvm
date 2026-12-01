function capture() {
  return new Error().stack;
}
const frames = capture().split("\n");
console.log(frames[1]);
console.log(frames[2]);
console.log(frames[2]);
