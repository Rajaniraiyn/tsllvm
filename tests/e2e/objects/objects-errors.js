function show(error) {
  console.log(typeof error, error.name, error.message, error + '');
}
show(new Error('oops'));
show(TypeError(42));
show(new RangeError());
show(ReferenceError('missing'));
show(new SyntaxError(null));
const error = new TypeError();
console.log(error instanceof Error, error instanceof TypeError, error instanceof RangeError);
console.log(error.constructor === TypeError, 'message' in error);
error.message = 'updated';
error.name = 'Custom';
show(error);
delete error.message;
show(error);

try {
  missingBinding;
} catch (e) {
  console.log(e.name, e.message, e instanceof ReferenceError, e instanceof Error);
}
try {
  null.foo;
} catch (e) {
  console.log(e.name, e.message, e instanceof TypeError);
}
const throwing = { get x() { throw new RangeError('from getter'); } };
try {
  throwing.x;
} catch (e) {
  console.log(e.name, e.message, e instanceof RangeError);
}

const withCause = new Error('outer', { get cause() { return 42; } });
console.log(withCause.message, withCause.cause);

function readOnly() {
  'use strict';
  function fixed() {}
  fixed.name = 'changed';
}
function noMethod() {
  const o = {};
  o.missing();
}
function noConstructor() {
  const invalid = 3;
  return new invalid();
}
try { readOnly(); } catch (e) { console.log(e.name, e.message); }
try { noMethod(); } catch (e) { console.log(e.name, e.message); }
try { noConstructor(); } catch (e) { console.log(e.name, e.message); }
try { 'test' in 3; } catch (e) { console.log(e.name, e.message); }
try { null["\ud800"]; } catch (e) {
  console.log(e instanceof TypeError, e.message.charCodeAt(e.message.length - 3));
}
