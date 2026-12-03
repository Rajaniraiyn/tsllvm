function affine(value: number, step: number): number {
  return value * 0.75 + step / 16;
}

function product() {
  let value = 3;
  for (let i = 0; i < 4095; i++) value *= -1;
  return value;
}

let value = product();
let checksum = 0;
for (let i = 0; i < 50000; i++) {
  value = affine(value, i & 255);
  checksum += value;
}
console.log(checksum);
