function makeClass(seed) {
  return class Named {
    field = seed;
    get value() { return this.field; }
    set value(value) { this.field = value; }
    ['double']() { return this.value * 2; }
    static same() { return Named === this; }
  };
}

class Point {
  x = 1;
  y;
  constructor(y) { this.y = y; }
  move(delta) { this.x += delta; }
}

class ColoredPoint extends Point {
  color = 'blue';
  constructor(y) {
    super(y);
    this.target = new.target.name;
  }
  move(delta) { super.move(delta * 2); }
}

const point = new ColoredPoint(2);
point.move(3);
console.log(Point, ColoredPoint, point);
console.log(point instanceof Point, point instanceof ColoredPoint);
console.log(ColoredPoint.toString());
const X = makeClass(3);
const Y = makeClass(10);
const x = new X();
console.log(x.double(), new Y().value, X.same(), x instanceof Y);
x.value = 4;
console.log(x);

class Original {
  static original() { return Original; }
  original() { return Original; }
}
const Saved = Original;
Original = 0;
console.log(Saved.original() === Saved, new Saved().original() === Saved);
const Inferred = class {};
console.log(Inferred, Inferred.name, Inferred.toString());

class FieldNames {
  ['callback'] = () => {};
  publicClass = class { static inferred = this.name; };
  #privateClass = class { static inferred = this.name; };
  read() { return this.#privateClass.inferred; }
}
const names = new FieldNames();
const holder = { ['objectKey']: class { static inferred = this.name; } };
console.log(names.callback.name, names.publicClass.inferred, names.read(), holder.objectKey.inferred);

class Display {
  static get name() {
    console.log('name read');
    return 'Visible';
  }
}
console.log(Display, new Display());
class NoDisplay {
  static get name() { throw undefined; }
}
try { console.log('discard entire line', NoDisplay, Display); }
catch (error) { console.log('caught class inspection', error === undefined); }

class FalseName {
  static name = false;
}
console.log(FalseName, new FalseName());
