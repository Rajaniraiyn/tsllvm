const first = {};
const second = {};
const token = Symbol("registration");
const registry = new FinalizationRegistry((holding) => {
  console.log("unexpected", holding);
});
registry.register(first, "one", token);
registry.register(second, "two", token);
console.log(registry.register.length, registry.unregister(token), registry.unregister(token));
queueMicrotask(() => console.log(first === second));
