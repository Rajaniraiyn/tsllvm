const object = {
  0xffn: function () {},
  9_007_199_254_740_993n: "wide",
  get 0o10n() { return "eight"; },
};
const { 0xffn: method, 0b1000n: eight } = object;
let selected;
({ 9007199254740993n: selected } = object);
console.log(method.name, eight, selected, Object.keys(object).join(","));

class Example {
  0xffn() { return "method"; }
  get 0b1000n() { return "getter"; }
  static 9007199254740993n = "static";
}
const instance = new Example();
console.log(instance[255](), instance[8], Example["9007199254740993"]);
console.log(Example.prototype[255].name, Object.getOwnPropertyDescriptor(Example.prototype, "8").get.name);
