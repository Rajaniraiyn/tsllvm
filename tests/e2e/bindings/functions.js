function fib(n) {
  return n < 2 ? n : fib(n - 1) + fib(n - 2);
}
console.log(fib(25));

function isEven(n) { return n === 0 ? true : isOdd(n - 1); }
function isOdd(n) { return n === 0 ? false : isEven(n - 1); }
console.log(isEven(10), isOdd(7), isEven(7));

function args(a, b, c) { return `${a} ${b} ${c}`; }
console.log(args(1), args(1, 2, 3, 4));

let total = 0;
function add(n) { total += n; }
add(5); add(10);
console.log(total);

function noReturn() {}
console.log(noReturn(), typeof noReturn, typeof fib(3), typeof "s", typeof null, typeof undefined, typeof notDeclared);

function nested(n) {
  function square(x) { return x * x; }
  return square(n) + 1;
}
console.log(nested(7));

function gcd(a, b) {
  while (b) {
    const t = b;
    b = a % b;
    a = t;
  }
  return a;
}
console.log(gcd(1071, 462));
