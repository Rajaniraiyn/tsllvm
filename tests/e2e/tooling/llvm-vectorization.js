const input = new Int32Array(96);
const output = new Int32Array(input.length);
for (let i = 0; i < input.length; ++i) {
  input[i] = i * 65537 - 0x80000000;
}
for (let i = 0; i < output.length; i += 4) {
  output[i] = input[i] * 3;
  output[i + 1] = input[i + 1] * 3;
  output[i + 2] = input[i + 2] * 3;
  output[i + 3] = input[i + 3] * 3;
}
let checksum = 0;
for (let i = 0; i < output.length; ++i) {
  checksum = (checksum ^ output[i]) + i | 0;
}
console.log(output[0], output[output.length - 1], checksum);
