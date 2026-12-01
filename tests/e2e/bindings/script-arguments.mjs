console.log(typeof arguments);
globalThis.arguments = ["realm"];
console.log(arguments[0], (() => arguments[0])());

function readOwn(value) {
  return arguments[0];
}

console.log(readOwn("local"));
console.log(delete globalThis.arguments, typeof arguments);
try {
  console.log(arguments);
} catch (error) {
  console.log(error.name);
}
