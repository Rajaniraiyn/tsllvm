function localeMethod(constructor) {
  const methods = Object.values(Object.getOwnPropertyDescriptors(constructor.prototype));
  for (const descriptor of methods) {
    const value = descriptor.value;
    if (typeof value === "function" && value.name.startsWith("toLocale")
        && value.name.endsWith("UpperCase")) {
      return value;
    }
  }
}

const escaped = [String, "i".constructor];
console.log(localeMethod(escaped.pop()).call("i", "tr"));
console.log(localeMethod(escaped.pop()).call("i", "tr"));
