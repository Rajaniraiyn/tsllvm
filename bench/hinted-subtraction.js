/** @param {number} left @param {number} right */
function difference(left, right) {
  return left - right;
}

let value = 0.125;
let checksum = 0;
for (let i = 0; i < 2000000; i++) {
  value = difference((i & 255) * 0.25, value);
  checksum += value;
}
console.log(checksum);
