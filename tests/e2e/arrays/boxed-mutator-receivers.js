const methods = Array.prototype;
console.log(methods.push.call(true, 1, 2), methods.unshift.call(7, "x"));
console.log(methods.pop.call(Symbol()), methods.shift.call(1n));
console.log(methods.splice.call(false, 0, 0, "inserted").length);
console.log(typeof methods.reverse.call(17), typeof methods.sort.call(false));
console.log(typeof methods.copyWithin.call("x", 0, 1));

let receiver;
Object.defineProperty(Number.prototype, "length", {
  configurable: true,
  get: function () {
    "use strict";
    receiver = this;
    return 1;
  },
});
const filled = methods.fill.call(42, "value");
console.log(filled === receiver, filled.valueOf(), filled[0]);
delete Number.prototype.length;

try {
  methods.pop.call("x");
} catch (error) {
  console.log(error.name);
}
