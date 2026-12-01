function digitChecksum(base) {
  let sum = 0;
  for (let i = 0; i < 100000; ++i) {
    const text = String(base + i * 7919);
    sum += text.charCodeAt(0) + text.charCodeAt(text.length - 1) + text.length;
  }
  return sum;
}

console.log(digitChecksum(0), digitChecksum(8000000000000000));
