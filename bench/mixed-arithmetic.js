function score(a, b) {
  return a * b + (a - b);
}

let checksum = 0;
for (let i = 0; i < 300000; i++) {
  const a = (i & 1) === 0 ? "6.25" : i & 31;
  const b = (i & 2) === 0 ? true : "2.5";
  checksum += score(a, b);
}
console.log(checksum);
