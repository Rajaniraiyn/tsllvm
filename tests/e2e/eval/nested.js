function nested(value) {
  let local = 10;
  const increment = eval("eval('() => ++local')");
  return [increment(), increment(), eval("eval('arguments[0]')"), local];
}
console.log(nested(3));

function Constructor() {
  this.constructed = eval("eval('new.target === Constructor')");
}
console.log(new Constructor().constructed);

class Parent {
  label() { return 'parent'; }
}
class Child extends Parent {
  #value = 'private';
  read() {
    return eval("eval('super.label() + this.#value')");
  }
}
console.log(new Child().read());

globalThis.other = 15;
function conditional(flag) {
  if (flag) eval("var other = 21");
  return eval("eval('other')");
}
console.log(conditional(false), conditional(true));
delete globalThis.other;

const wrapperTarget = () => eval("new.target === undefined");
console.log(wrapperTarget());
