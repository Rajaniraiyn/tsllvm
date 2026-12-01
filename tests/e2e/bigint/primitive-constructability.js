function Empty() {}
for (const intrinsic of [Symbol, BigInt]) {
  const result = Reflect.construct(Empty, [], intrinsic);
  console.log(Object.getPrototypeOf(result) === intrinsic.prototype);
  class Derived extends intrinsic {}
  console.log(Object.getPrototypeOf(Derived) === intrinsic);
  try {
    new Derived({ valueOf() { throw new Error("unexpected conversion"); } });
  } catch (error) {
    console.log(error.name, error.message);
  }
  try {
    new intrinsic();
  } catch (error) {
    console.log(error.name, error.message);
  }
}
console.log(typeof Symbol("ok"), typeof BigInt(1));
