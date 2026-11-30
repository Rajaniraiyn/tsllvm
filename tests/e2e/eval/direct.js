function sloppy(parameter) {
  var saved = 4;
  const read = eval("var saved; saved += parameter; () => saved");
  const inside = eval("var parameter = 7; parameter");
  console.log(saved, read(), inside, arguments[0]);
  saved = 12;
  console.log(read());
}
sloppy(3);

function strict(parameter) {
  "use strict";
  var local = 4;
  console.log(eval("var local = 7; local"), local);
  eval("parameter += 1");
  console.log(parameter, arguments[0], eval(""), eval("let x = 1;"));
}
strict(10);

const result = [];
for (let index = 0; index < 3; index++) {
  const evaluate = () => eval("() => index");
  result.push(evaluate());
}
console.log(result[0](), result[1](), result[2]());

function conflict(run) {
  let value = 8;
  if (run) {
    try {
      eval('console.log("must stay unreachable"); var value = 1');
    } catch (error) {
      console.log(error.name, error.message, value);
    }
  }
}
conflict(false);
conflict(true);

function beforeInitialization() {
  try {
    eval("let copy = later; copy");
  } catch (error) {
    console.log(error.name, error.message);
  }
  let later = 9;
  console.log(eval("later"));
}
beforeInitialization();

function Ctor() {
  this.isConstructor = eval("new.target === Ctor");
}
console.log(new Ctor().isConstructor);

class Parent {
  constructor(value) { this.value = value; }
  read() { return this.value; }
  static label() { return "Parent"; }
}
class Child extends Parent {
  constructor(value) {
    eval("super(value)");
    this.readAgain = eval("() => super.read()");
  }
  field = eval("this instanceof Child");
  static {
    this.labelFromEval = eval("super.label()");
  }
}
const child = new Child(42);
console.log(child.readAgain(), Child.labelFromEval, child.field);

class Named {
  #number = 17;
  static {
    const constructor = eval("Named");
    this.innerName = constructor === this;
  }
  makeReader() {
    return eval("() => this.#number");
  }
}
console.log(Named.innerName, new Named().makeReader()());
