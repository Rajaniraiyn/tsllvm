const buffer = new Uint8Array(1_000_320);
const values = buffer.subarray(128, 1_000_128);
values[values.length - 1] = 255;
let checksum = 0;
for (let i = 0; i < 128; ++i) {
  checksum += values.indexOf(255, i);
  checksum += Number(values.includes(254, i));
}
console.log(checksum);
