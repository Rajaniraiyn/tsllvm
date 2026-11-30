function accumulator(seed) {
  return (delta) => {
    seed = (seed * 17 + delta) & 65535;
    return seed;
  };
}

const left = accumulator(1);
const right = accumulator(3);
let checksum = 0;
for (let i = 0; i < 500000; ++i) checksum ^= left(i) + right(i);
console.log(checksum);
