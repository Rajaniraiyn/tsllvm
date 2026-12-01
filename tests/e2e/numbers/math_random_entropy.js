let valid = 0;
for (let i = 0; i < 130; ++i) {
  const value = Math.random();
  if (typeof value === "number" && value >= 0 && value < 1 && !Object.is(value, -0))
    ++valid;
}
console.log(valid);
