function packed(iterations) {
  const values = [2147483647, 1, 2, 3];
  let index = 0;
  for (let i = 0; i < iterations; i++) {
    const next = (index + 1) & 3;
    values[index] = (values[index] + values[next] + i) | 0;
    index = next;
  }
  return values[0] + values[1] + values[2] + values[3];
}

function generic(index) {
  const values = [7, -0];
  return values[index];
}

console.log(packed(13), generic(2), 1 / generic(1));
