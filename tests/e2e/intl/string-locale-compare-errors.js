for (const name of Object.getOwnPropertyNames(String.prototype)) {
  if (!name.endsWith("Compare")) continue;
  const method = String.prototype[name];
  for (const receiver of [null, undefined, Symbol()]) {
    try {
      method.call(receiver, { toString() { throw "argument was coerced"; } });
    } catch (error) {
      console.log(error.name);
    }
  }
  try {
    method.call("a", { toString() { throw "argument conversion"; } });
  } catch (error) {
    console.log(error === "argument conversion" ? "argument conversion" : error.name);
  }
}
