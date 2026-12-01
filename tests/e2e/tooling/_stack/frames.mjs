function capture() {
  return new Error().stack;
}
console.log(capture().split("\n")[1]);
console.log(new Error().stack.split("\n")[1]);
