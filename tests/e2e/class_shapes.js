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
