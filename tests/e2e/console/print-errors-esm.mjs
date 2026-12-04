// An ES module that never reads `stack` still prints the stack Node prints
// for an Error that reaches console.log through a call and a store.
function make(message) {
  return new Error(message);
}
const list = [make("first")];
console.log(list[0]);

class HttpError extends Error {
  constructor(status) {
    super(`status ${status}`);
    this.status = status;
  }
}
console.log(new HttpError(404));

async function fail() {
  await null;
  throw new RangeError("later");
}
try {
  await fail();
} catch (error) {
  console.log(error);
}
