function steps(n) {
  let count = 0;
  while (n !== 1) {
    if ((n & 1) === 0) n /= 2;
    else n = 3 * n + 1;
    count++;
  }
  return count;
}

let checksum = 0;
for (let n = 1; n <= 30000; n++) checksum += steps(n);
console.log(checksum);
