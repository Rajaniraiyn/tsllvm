function select(key, value) {
  switch (key) {
    case 0: return value + 3;
    case 1: return value ^ 11;
    case 2: return value - 19;
    case 3: return value << 1;
    case 4: return value >>> 2;
    case 5: return value | 97;
    case 6: return value * 3;
    default: return value + 71;
  }
}

let checksum = 0;
for (let i = 0; i < 500000; i++) {
  checksum ^= select(i & 7, i ^ checksum);
}
console.log(checksum);
