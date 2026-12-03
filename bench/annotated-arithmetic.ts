function affine(value: number, step: number, offset: number): number {
  return value * 0.75 + step / 16 + offset / 16;
}

const offset = process.argv[2] === "--force-miss" ? "16" as unknown as number : 16;
let value = 0.125;
let checksum = 0;
for (let i = 0; i < 2000000; i++) {
  value = affine(value, i & 255, offset);
  checksum += value;
}
console.log(checksum);
