function checksum(word) {
  let total = 0;
  for (let i = 0; i < 5; i++) {
    const unsigned = word >>> 0;
    total = (total + unsigned) | 0;
    word ^= total;
    console.log(unsigned, total, (total - unsigned) | 0, unsigned >>> 16);
  }
}

checksum(-1);
checksum(2147483648);
checksum(1.25);
checksum(-0);
