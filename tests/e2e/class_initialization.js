let order = '';
function mark(event) {
  order += event + ' ';
  return event;
}

class Base {
  base = mark('base field');
  constructor() { mark('base body'); }
  get report() { return this.own; }
  set report(value) { this.own = value; }
  static get value() { return this.id; }
}

class Sub extends Base {
  [mark('instance key')] = mark('instance field');
  static [mark('static key')] = mark('static field');
  static {
    let label = 'static block';
    mark(label);
    this.id = 21;
  }
  static [mark('method key')]() {}
  own = mark('own field');
  constructor() {
    mark('before super');
    super();
    mark('after super');
  }
  static read() { return super.value; }
  read() { return super['report']; }
  write(value) { super.report = value; }
}

const item = new Sub();
item.write('changed');
console.log(order);
console.log(item.read(), Sub.read());
console.log(Sub);

const attached = { __proto__: Sub.prototype, read() { return super.report; } };
attached.own = 87;
console.log(attached.read());
const read = attached.read;
const borrowed = { own: 93, read };
console.log(borrowed.read());

const alternate = { get report() { return this.own + '!'; } };
Sub.prototype.__proto__ = alternate;
console.log(item.read(), attached.read());

try {
  class BadStatic {
    static [mark('prototype')] = mark('unreachable initializer');
    static [mark('unreachable key')]() {}
  }
} catch (error) {
  console.log(error.name, error.message, order);
}
