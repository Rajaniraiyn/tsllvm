class Example {
  constructor() {
    this.stack = new Error().stack;
  }
}
console.log(new Example().stack.split("\n")[1]);

async function inner() {
  await 0;
  return new Error().stack;
}
async function outer() {
  return await inner();
}
console.log((await outer()).split("\n")[2]);

Error.prepareStackTrace = (error, calls) => calls[0].toString();
console.log(new Example().stack);
console.log(new (function () { this.stack = new Error().stack; })().stack);
Error.prepareStackTrace = (error, calls) => calls[1].toString();
console.log(await outer());
