Error.stackTraceLimit = 3;
const target = {
  get value() { return new Error("object getter").stack; },
};
class Example {
  get value() { return new Error("class getter").stack; }
}
function read(receiver) { return receiver.value; }
console.log(read(target));
console.log(read(new Example()));
