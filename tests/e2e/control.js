function collatz(n) {
  let steps = 0;
  while (n !== 1) {
    if (n % 2 === 0) n = n / 2;
    else n = 3 * n + 1;
    steps++;
  }
  return steps;
}
console.log(collatz(27), collatz(97));

let out = "";
outer: for (let i = 0; i < 5; i++) {
  for (let j = 0; j < 5; j++) {
    if (j === 3) continue outer;
    if (i === 3) break outer;
    out += i + "" + j + " ";
  }
}
console.log(out);

let k = 0;
do { k += 2; } while (k < 9);
console.log(k);

block: {
  console.log("in block");
  if (k > 5) break block;
  console.log("not reached");
}

console.log(0 || "default", 1 && "yes", null ?? "fallback", 0 ?? "zero kept", "" || 0 || null);
let a = null;
a ??= 5; a ||= 6; a &&= 7;
console.log(a, true ? "t" : "f", 0 ? "t" : "f");
let count = 0;
for (;;) { if (++count >= 4) break; }
console.log(count, (1, 2, 3), void 0);
for (var v = 0; v < 3; v++) {}
console.log(v);
