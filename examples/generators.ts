function* count(n: number) {
  let i = 0;
  yield i;
  i = i + n;
  yield i;
  i = i + n;
  yield i;
}
let g = count(10);
console.log(g);
let r = g.next();
console.log(r);
console.log(g.next());
for (let v of count(100)) {
  console.log(v);
}
