class Layout {
  a = 1;
  b = 2;
  c = 3;
  d = 4;
  e = 5;
  f = 6;
  g = 7;
  h = 8;
  i = 9;
  constructor(alternate) {
    if (alternate) {
      delete this.a;
      this.b = 'changed';
      this.extra = true;
    }
  }
}
function read(value) { return value.b; }
const first = new Layout(false);
const second = new Layout(false);
const third = new Layout(true);
const fourth = new Layout(false);
console.log(first, second, third, fourth);
console.log(read(first), read(second), read(third), read(fourth));

class VariableLayout extends Layout {
  constructor(extra) {
    super(false);
    if (extra) {
      this.j = 10;
      this.k = 11;
      this.l = 12;
      this.m = 13;
      this.n = 14;
      this.o = 15;
      this.p = 16;
      this.q = 17;
    }
  }
}
console.log(new VariableLayout(false).q, new VariableLayout(true).q, new VariableLayout(false).q);

class LiteralPrefix {
  first = "string";
  second = true;
  third = null;
  fourth;
  ["first"] = 5;
  observed = Object.keys(this).join(",");
  later = 7;
}
for (let i = 0; i < 2; ++i) {
  const item = new LiteralPrefix();
  console.log(item.first, item.second, item.third, item.fourth, item.observed, item.later);
}

class ReturningBase {
  constructor() {
    return new Proxy({}, {
      defineProperty(target, key, descriptor) {
        console.log("define", key, descriptor.value);
        return Reflect.defineProperty(target, key, descriptor);
      },
    });
  }
}
class ReturningDerived extends ReturningBase {
  a = 1;
  b = 2;
}
console.log(new ReturningDerived().b);
