"use strict";

class DerivedStack extends DisposableStack {}
const stack = new DerivedStack();
const proto = DisposableStack.prototype;
console.log(DisposableStack.length, stack.disposed, proto.dispose === proto[Symbol.dispose]);
console.log(Object.prototype.toString.call(stack), Object.getOwnPropertyNames(proto).join(","));

const resource = {
  get [Symbol.dispose]() {
    console.log("lookup");
    return function () { console.log("use", this === resource, arguments.length); };
  },
};
console.log(stack.use(resource) === resource, stack.use(null), stack.use(undefined));
console.log(stack.adopt(3, function (value) { console.log("adopt", this, value, arguments.length); }));
stack.defer(function () { console.log("defer", this, arguments.length); });
const moved = stack.move();
console.log(stack.disposed, moved.disposed, moved instanceof DerivedStack);
stack.dispose();
console.log(moved.dispose(), moved.disposed);
moved.dispose();

const nested = new DisposableStack();
nested.defer(() => { throw "first"; });
nested.defer(() => { throw undefined; });
nested.defer(() => console.log("disposed during cleanup", nested.disposed, nested.dispose()));
try { nested.dispose(); }
catch (error) { console.log(error instanceof SuppressedError, error.message, error.error, error.suppressed); }

const reentrant = new DisposableStack();
let target;
reentrant.defer(() => console.log("moved during lookup"));
reentrant.use({ get [Symbol.dispose]() {
  target = reentrant.move();
  return () => console.log("discarded after move");
} });
target.dispose();

for (const call of [() => DisposableStack(), () => proto.dispose.call({}),
  () => moved.defer(1), () => new DisposableStack().use({}), () => new DisposableStack().use(4)]) {
  try { call(); } catch (error) { console.log(error.name, error.message); }
}
