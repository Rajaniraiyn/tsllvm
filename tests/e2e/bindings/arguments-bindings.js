function mapped(x, y) {
  console.log(arguments.length, arguments[0], arguments[2], arguments.callee === mapped);
  x = 10;
  console.log(arguments[0]);
  arguments[1] = 11;
  console.log(y);
  delete arguments[0];
  x = 12;
  arguments[0] = 13;
  console.log(x, arguments[0]);
  return () => arguments;
}
const read = mapped(1, 2, 3);
console.log(read());

function duplicates(x, x) {
  arguments[0] = 4;
  console.log(x, arguments[0], arguments[1]);
  x = 5;
  console.log(arguments[0], arguments[1]);
}
duplicates(1, 2);
duplicates(1);

function unmapped(x = arguments[1]) {
  console.log(x, arguments.length);
  x = 40;
  arguments[0] = 41;
  console.log(x, arguments[0]);
  try {
    console.log(arguments.callee);
  } catch (e) {
    console.log(e.name, e.message);
  }
}
unmapped(undefined, 42);

function strict(x) {
  "use strict";
  arguments[0] = 9;
  console.log(x, arguments[0], typeof arguments);
}
strict(8);

function bindingDeletion() {
  return delete arguments;
}
console.log(bindingDeletion());

function withVar() {
  var arguments;
  return arguments.length;
}
console.log(withVar(1, 2));

class Base {
  score() { return 20; }
}
class Derived extends Base {
  score({n = 3} = {}) {
    return () => super.score() + arguments.length + n;
  }
}
const score = new Derived().score({});
console.log(score());
