const key = ["capture", "StackTrace"].join("");
const descriptor = Object.getOwnPropertyDescriptor(Error, key);
console.log(typeof descriptor.value, descriptor.value.name);
console.log(Reflect.get(Error, key) === descriptor.value);
