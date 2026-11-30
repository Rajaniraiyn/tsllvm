function sum(count) {
  let total = 0;
  for (let i = 0; i < count; i++) {
    total += (i & 31) - 15;
  }
  return total;
}
console.log(sum(2000003));
