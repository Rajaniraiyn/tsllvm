let signed = 123456789;
let unsigned = 4294967295;
let fraction = -0.75;
for (let shift = -1; shift < 36; shift++) {
  signed = (signed ^ (signed << shift)) >> (unsigned & 3);
  unsigned = (unsigned ^ signed ^ fraction) >>> shift;
  fraction += 1.5;
}
console.log(signed, unsigned, fraction);

console.log((2 ** 83 + 2 ** 31) | 0, (-0 >>> 0), (65536 << -1));
console.log((9n & 3n), ("-3" >>> 1));
