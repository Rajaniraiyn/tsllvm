function accumulator(seed) {
  return (delta) => {
    seed = (seed * 17 + delta) & 65535;
    return seed;
  };
}

const left = accumulator(1);
const right = accumulator(3);
let checksum = 0;
for (let i = 0; i < 100; ++i) checksum ^= left(i) + right(i);
console.log(checksum);

function escaping(seed) {
  return (delta) => {
    seed = seed + delta;
    return seed;
  };
}

const escaped = escaping(10);
const alias = { call: escaped };
console.log(escaped(2), alias.call("!"), escaped(3));

function optional(seed) {
  return (delta) => {
    seed = seed + delta;
    return seed;
  };
}

const missing = optional(4);
console.log(missing(), missing(2));
