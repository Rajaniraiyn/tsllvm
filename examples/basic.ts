let x: number = 40;
let y = 2;
function add(a: number, b: number): number {
  return a + b;
}
console.log("hello", add(x, y));
console.warn("warn", x);
if (x > y) {
  console.log("big");
}
let i = 0;
while (i < 3) {
  console.log(i);
  i++;
}
for (let k = 0; k < 2; k++) {
  console.error("e", k);
}
