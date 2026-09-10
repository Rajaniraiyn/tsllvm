// pure JavaScript — no annotations needed
function fib(n) {
  if (n < 2) {
    return n;
  }
  return fib(n - 1) + fib(n - 2);
}
let total = 0;
for (let i = 0; i < 10; i++) {
  total += i;
}
console.log(fib(10));
console.log(total);
let m = new Map();
m.set(1, 2);
console.log(m.get(1));
