function accumulate(value) {
  for (let i = 0; i < 3; i++) value = value * value + 1n;
  return value;
}

console.log(accumulate((1n << 48n) + 1n) % 65537n);
