Error.stackTraceLimit = 1;
const error = new Error("before", { cause: "cause" });
console.log(Reflect.ownKeys(error).join(","));
error.message = "after";
console.log(error.stack);
error.message = "ignored";
console.log(error.stack);
error.stack = "override";
console.log(error.stack);

let calls = 0;
Error.prepareStackTrace = (holder, frames) => {
  console.log(holder.name, holder.message, ++calls);
  return frames.length;
};
Error.stackTraceLimit = 0;
const make = TypeError;
const typed = make({ toString() {
  Error.stackTraceLimit = 1;
  return "coerced";
} });
console.log(typed.stack, typed.stack);
