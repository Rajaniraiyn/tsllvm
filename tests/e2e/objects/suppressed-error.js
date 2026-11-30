const original = { source: "original" };
const cleanup = { source: "cleanup" };
const failure = SuppressedError(cleanup, original, {
  toString() {
    console.log("message coerced");
    return "both failed";
  },
});
console.log(failure.name, failure.message, failure.error === cleanup, failure.suppressed === original);
console.log(Object.getPrototypeOf(SuppressedError) === Error, failure instanceof Error);
console.log(Object.getOwnPropertyNames(SuppressedError.prototype).join(","));
console.log(SuppressedError.name, SuppressedError.length, Object.keys(failure).length);
for (const property of ["error", "suppressed", "message"]) {
  const desc = Object.getOwnPropertyDescriptor(failure, property);
  console.log(property, desc.writable, desc.enumerable, desc.configurable);
}

class CleanupError extends SuppressedError {}
const empty = new CleanupError();
console.log(empty instanceof CleanupError, empty instanceof SuppressedError,
  Object.prototype.hasOwnProperty.call(empty, "message"), empty.error, empty.suppressed);
try {
  new SuppressedError(cleanup, original, Symbol());
} catch (error) {
  console.log(error.name);
}

const order = [];
function Target() {}
const newTarget = new Proxy(Target, {
  get(target, key) {
    order.push(key);
    return 0;
  },
});
const constructed = Reflect.construct(SuppressedError, [1, 2, {
  toString() { order.push("message"); return "x"; },
}], newTarget);
console.log(order.join(","), Object.getPrototypeOf(constructed) === SuppressedError.prototype);
