function descend(n, seed) {
  if (n === 0) return seed;
  const next = ((seed << 5) ^ n ^ (seed >>> 7)) | 0;
  return (descend(n - 1, next) + seed) | 0;
}

let checksum = 0;
for (let i = 0; i < 500; i++) checksum = (checksum + descend(1024, i + 1)) | 0;
console.log(checksum);
