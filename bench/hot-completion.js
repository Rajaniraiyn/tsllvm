function checkedStep(value, delta) {
  if (delta < 0) throw delta;
  return (value * 17 + delta) & 65535;
}

let value = 1;
let checksum = 0;
for (let i = 0; i < 500000; ++i) {
  try {
    value = checkedStep(value, i);
  } catch (failure) {
    value = -failure;
  }
  checksum ^= value;
}
console.log(checksum);
