const originalAbs = Math.abs;
let sum = 0;
for (let i = 0; i < 4; i++) {
  const item = { value: -i };
  sum += Math.abs(item.value);
  if (i === 1) Math.abs = (value) => originalAbs(value) + 10;
}
Math.abs = originalAbs;
console.log(sum, Math.abs(-3));
