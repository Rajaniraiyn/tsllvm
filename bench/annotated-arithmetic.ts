function affine(value: number, step: number): number {
  return value * 0.75 + step / 16;
}

let value = 0.125;
let checksum = 0;
for (let i = 0; i < 2000000; i++) {
  value = affine(value, i & 255);
  checksum += value;
}
console.log(checksum);
