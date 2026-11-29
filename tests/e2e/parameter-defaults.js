let outside = 3;
function defaults(a = outside, {x = a + 1} = {}, fn = () => a) {
  let outside = 100;
  console.log(a, x, fn(), outside);
}
defaults();
defaults(null, {x: 9});
defaults(4, {});

function before(a = b, b = 2) {
  return a + b;
}
try {
  before();
} catch (e) {
  console.log(e.name, e.message);
}

function deferred(a = () => b, b = 10) {
  return a();
}
console.log(deferred());

const arrow = (a = function () {}, b = a.name) => b;
console.log(arrow(), arrow.length);
const arity = function ({x}, b = 0, c) { return x + b + c; };
console.log(arity.length, arity({x: 1}, undefined, 2));

function separate(a = 6, fromParameters = () => a) {
  var a = 7;
  return fromParameters() + a;
}
console.log(separate());

function declaration(a = 8, fromParameters = () => a) {
  function a() { return 9; }
  return fromParameters() + a();
}
console.log(declaration());

function discard(first, ...unused) {
  console.log(first, discard.length);
}
function extra() {
  console.log("extra evaluated");
}
discard(19, extra());

try {
  defaults(1, null);
} catch (e) {
  console.log(e.message);
}
function nullDefault({x} = null) { return x; }
try {
  nullDefault();
} catch (e) {
  console.log(e.message);
}
