const values = [];
for (let i = 0; i < 1024; ++i) values[i] = i;
let checksum = 0;
for (let i = 0; i < 500000; ++i) {
  const slot = (i * 17) & 1023;
  const next = (values[slot] * 17 + i) & 65535;
  values[slot] = next;
  checksum ^= next;
}
console.log(checksum);
