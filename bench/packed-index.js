const values = [0, 1, 2, 3, 4, 5, 6, 7];
let slot = 0;
for (let i = 0; i < 1000000; i++) {
  const other = slot < 5 ? slot + 3 : slot - 5;
  values[slot] = (values[slot] + values[other] + i) | 0;
  slot = slot < 7 ? slot + 1 : 0;
}
console.log(values[0], values[1], values[2], values[3], values[4], values[5], values[6], values[7]);
