Error.stackTraceLimit = 1;
const object = {
  run() { return new Error("object method"); },
  get value() { return new Error("object getter"); },
};
class Example {
  run() { return new Error("class method"); }
  get value() { return new Error("class getter"); }
}
const instance = new Example();
console.log(object.run().stack);
console.log(instance.run().stack);
Error.prepareStackTrace = (_, [site]) =>
  JSON.stringify([
    site.getFunctionName(), site.getMethodName(), site.getTypeName(),
    site.getThis(), site.getFunction(), site.toString(),
  ]);
console.log(object.run().stack);
console.log(object.value.stack);
console.log(instance.run().stack);
console.log(instance.value.stack);
