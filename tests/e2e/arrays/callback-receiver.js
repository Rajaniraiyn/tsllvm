Boolean.prototype.length = 2;
Boolean.prototype[0] = 3;
Boolean.prototype[1] = 4;

let seen;
const receiver = { label: "thisArg" };
const callback = new Proxy(function (value) {
  return value * 2;
}, {
  apply(target, thisArg, args) {
    const [value, index, object] = args;
    if (seen === undefined) seen = object;
    console.log(thisArg.label, value, index, object instanceof Boolean, object === seen);
    return Reflect.apply(target, thisArg, args);
  },
});

console.log(Array.prototype.map.call(false, callback, receiver).join(","));
console.log(Array.prototype.reduceRight.call(false, (total, value, index, object) => {
  console.log(index, typeof object, object.valueOf(), object === seen);
  return total + value;
}, 0));
console.log(Array.prototype.find.call("xy", (value, index, object) => {
  console.log(value, index, object instanceof String, object.valueOf());
  return index === 1;
}));
