class Methods {
  async #instance() {}
  static async *#generator() {}
  async *publicGenerator() {}
  static task = async function () {};

  instance() {
    return this.#instance;
  }

  static generator() {
    return this.#generator;
  }
}

for (const fn of [
  new Methods().instance(),
  Methods.generator(),
  Methods.prototype.publicGenerator,
  Methods.task,
  { async [Symbol.for("task")]() {} }[Symbol.for("task")],
]) {
  const descriptor = Object.getOwnPropertyDescriptor(fn, "name");
  console.log(descriptor.value, descriptor.writable, descriptor.enumerable, descriptor.configurable);
  Object.defineProperty(fn, "name", { value: "replacement" });
  console.log(fn.name);
}
