let total = 0;
for (let x of [1, 2, 3, 4]) {
  total += x;
}
console.log(total);
let s = new Set([10, 20]);
for (let v of s) {
  console.log(v);
}
let m = new Map();
m.set(1, 100);
m.set(2, 200);
for (let p of m) {
  console.log(p[0] + p[1]);
}
