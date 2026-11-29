function Point(x, y) {
  this.x = x;
  this.y = y;
}
Point.prototype.sum = function sum() { return this.x + this.y; };
const p = new Point(2, 3);
console.log(p.x, p.sum(), p instanceof Point, Point.prototype.constructor === Point);
console.log(p);
Point.prototype = { replacement: true };
const q = new Point(4, 5);
console.log(p instanceof Point, q instanceof Point, q.replacement);
function ReturnsObject() { return { ok: true }; }
function ReturnsPrimitive() { this.ok = true; return 8; }
const alternate = new ReturnsObject();
const receiver = new ReturnsPrimitive();
console.log(alternate.ok, alternate instanceof ReturnsObject, receiver.ok, receiver instanceof ReturnsPrimitive);

function strictThis() { 'use strict'; return this; }
const detached = strictThis;
const method = { f: strictThis, saved() { return () => () => this; } };
console.log(strictThis() === undefined, detached() === undefined, method.f() === method);
const make = method.saved();
const get = make();
console.log(get() === method);
const src = { method() { return 1; } };
console.log(src.method.name, src.method.prototype, src.method + '');

const methodName = 'computed';
const named = {
  [methodName]() {},
  ['lambda']: () => 1,
  ['function']: function () {},
};
console.log(named.computed.name, named.lambda.name, named.function.name);
