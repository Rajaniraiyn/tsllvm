let state = 123456789;
let checksum = 0;
for (let i = 0; i < 1000000; i++) {
  state ^= state << 13;
  state ^= state >>> 17;
  state ^= state << 5;
  checksum = (checksum + (state >>> 0)) | 0;
}
console.log(checksum);
