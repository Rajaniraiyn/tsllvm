class Methods {
  static /* before */ async /* inside */ task() { return 1; }
  static // before
  async /* inside */ * /* before name */ generate() { yield 2; }
  static /* before */ * sync() { yield 3; }
  static /* before */ get value() { return 4; }
  ordinary() {}
}

for (const fn of [
  Methods.task,
  Methods.generate,
  Methods.sync,
  Object.getOwnPropertyDescriptor(Methods, "value").get,
  Methods.prototype.ordinary,
]) {
  console.log(Function.prototype.toString.call(fn));
}
