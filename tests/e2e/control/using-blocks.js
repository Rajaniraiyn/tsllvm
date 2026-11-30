function resource(name) {
  return {
    get [Symbol.dispose]() {
      console.log("lookup", name);
      return function () { console.log("dispose", name, this === value); };
    },
  };
}

const value = resource("return");
function returning() {
  using a = value, b = null;
  Object.defineProperty(a, Symbol.dispose, { value: () => console.log("replacement") });
  try { a = null; } catch (error) { console.log(error.name, error.message); }
  return 10;
}
console.log("result", returning());

outer: for (let i = 0; i < 3; ++i) {
  using item = { [Symbol.dispose]() { console.log("loop", i); } };
  if (i === 0) continue outer;
  break outer;
}

try {
  using first = { [Symbol.dispose]() { throw "cleanup"; } };
  using second = { [Symbol.dispose]() { console.log("second"); } };
  throw undefined;
} catch (error) {
  console.log(error instanceof SuppressedError, error.error === "cleanup", error.suppressed === undefined);
}

try {
  using first = { [Symbol.dispose]() { console.log("partial registration"); } };
  using invalid = 3;
} catch (error) { console.log(error.name, error.message); }

function* suspended() {
  using item = { [Symbol.dispose]() { console.log("generator cleanup"); } };
  yield "yielded";
}
const iterator = suspended();
console.log(iterator.next().value);
console.log(iterator.return("closed").value);
