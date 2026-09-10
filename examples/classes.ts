class Point {
  x = 0;
  y = 0;
  constructor(x: number, y: number) {
    this.x = x;
    this.y = y;
  }
  sum(): number {
    return this.x + this.y;
  }
}
let p = new Point(3, 4);
console.log(p);
console.log(p.sum());
p.x = 10;
console.log(p.sum());
