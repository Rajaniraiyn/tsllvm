function total(count) {
  let sum = 0;
  for (let i = 0; i < count; i++) {
    sum += Math.abs(-i);
  }
  return sum;
}

console.log(total(6));
const abs = Math.abs;
Math.abs = (value) => abs(value) + 10;
console.log(total(6));
Math.abs = abs;
console.log(total(6));
