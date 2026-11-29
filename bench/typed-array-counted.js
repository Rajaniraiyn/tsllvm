function initialize(values) {
  for (let i = 0; i < 1048576; ++i) values[i] = i;
}

function sum(values) {
  let total = 0;
  for (let i = 0; i < 1048576; ++i) total += values[i];
  return total;
}

const values = new Float64Array(1048576);
initialize(values);
console.log(sum(values));
