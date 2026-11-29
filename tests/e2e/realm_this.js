const root = this;
root.x = 1;
const captured = () => this;
function sloppy() {
  return this;
}
function strict() {
  "use strict";
  return this;
}
const object = { sloppy, strict };
const detached = object.sloppy;
console.log(root === captured(), root === globalThis, root.x, globalThis.x);
console.log(sloppy() === globalThis, detached() === globalThis, strict());
console.log(object.sloppy() === object, object.strict() === object);
console.log(sloppy.call(2).valueOf(), strict.call(2));
