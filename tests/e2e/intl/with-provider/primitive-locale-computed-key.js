function upper(suffix) {
  const method = String.prototype["toLocale" + suffix];
  return method.call("i", "tr");
}
console.log(upper("UpperCase"));

function reflect(prototype, suffix) {
  const key = {
    [Symbol.toPrimitive]() {
      console.log("key");
      return "toLocale" + suffix;
    },
  };
  return Reflect.get(prototype, key);
}
const format = reflect(Number.prototype, "String");
console.log(format.call(1234, "de-DE"));
const savedUpper = reflect(String.prototype, "UpperCase");
console.log(savedUpper.call("i", "tr"));

const reflectedKey = Object.keys({ toLocaleUpperCase: 0 })[0];
console.log("i"[reflectedKey]("tr"));
