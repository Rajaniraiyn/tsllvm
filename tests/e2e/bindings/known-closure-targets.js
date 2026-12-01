function make(seed) {
  return (delta) => {
    seed = (seed * 17 + delta) & 65535;
    return seed;
  };
}

function choose(flag) {
  if (flag) return (value) => value + 1;
  return (value) => value - 1;
}

const left = make(1);
const right = make(3);
const other = choose(false);
console.log(left(1), right(1), left(2), right(2), other(5));
