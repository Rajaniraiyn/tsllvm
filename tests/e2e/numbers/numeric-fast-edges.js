function operations(a, b) {
  console.log(a - b, a * b, a / b, a % b);
  console.log(a < b, a <= b, a > b, a >= b);
  console.log(a | b, a ^ b, a & b, a << b, a >> b, a >>> b);
}
operations(-0, 0);
operations(0, -1);
operations(2147483647, 2);
operations(-2147483648, -1);
operations(4294967295, 32);
operations(4294967295.75, -1);
operations(Infinity, NaN);
operations("2.5", true);
console.log(9n - 2n, 9n * 2n, 9n % 2n, 9n >> 2n, 9n < 2n);

const left = { valueOf() { console.log("left"); return 8; } };
const right = { valueOf() { console.log("right"); return 3; } };
console.log(left - right, left <= right, left >>> right);

try {
  console.log(3n * 4);
} catch (error) {
  console.log(error.name, error.message);
}
