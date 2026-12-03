const descriptor = Object.getOwnPropertyDescriptor(Error, "captureStackTrace");
const capture = descriptor.value;
console.log(descriptor.enumerable, descriptor.writable, descriptor.configurable);
console.log(capture.name, capture.length, capture.toString());

Error.stackTraceLimit = 0;
let visits = 0;
Error.prepareStackTrace = (target, sites) => {
  console.log(target.message, sites.length, ++visits);
  capture(target);
  return "formatted";
};

const target = { message: "captured" };
console.log(capture(target));
console.log(Object.keys(target).join(","));
console.log(target.stack, target.stack, visits);

Error.captureStackTrace = object => { object.stack = "replacement"; };
const replacement = {};
Error.captureStackTrace(replacement);
console.log(replacement.stack);

function validate(action) {
  try {
    action();
  } catch (error) {
    console.log(error.name, error.message);
  }
}
validate(() => new capture({}));
validate(() => capture(undefined));
validate(() => capture(new Proxy({}, {})));
validate(() => capture(Object.preventExtensions({})));
validate(() => capture(Object.defineProperty({}, "stack", { value: 0 })));
