const original = Promise.try;
const descriptor = Object.getOwnPropertyDescriptor(Promise, "try");
console.log(original.name, original.length, descriptor.writable, descriptor.enumerable, descriptor.configurable);

const first = Promise.try(function (a, b) {
  "use strict";
  console.log("callback", this === undefined, arguments.length, a, b);
  return { then(resolve) { console.log("assimilate"); resolve(a + b); } };
}, 3, 4);
first.then(value => console.log("fulfilled", value));
console.log("after call");
Promise.try(() => { throw undefined; }).catch(value => console.log("thrown", value));
for (const value of [0, 4n, Symbol(), "a".repeat(101)]) {
  Promise.try(value).catch(error => console.log(error.name, error.message));
}

function Custom(executor) {
  console.log("construct");
  executor(value => { this.answer = value; }, value => { throw value; });
}
const custom = Reflect.apply(original, Custom, [x => x, 42]);
console.log(custom instanceof Custom, custom.answer);
try { Reflect.apply(original, Custom, [() => { throw "reject threw"; }]); }
catch (error) { console.log(error === "reject threw"); }
try { Reflect.apply(original, null, [() => {}]); }
catch (error) { console.log(error.name, error.message); }

Promise.try = f => original.call(Promise, () => f() * 2);
Promise.try(() => 9).then(value => console.log("wrapped", value));
