let small = 1n;
for (let i = 0; i < 250000; i++) {
  small = (small * 25173n + 1013904223n) & 0xffffffffn;
}
let wide = 1n << 133n;
const modulus = (1n << 151n) - 75n;
for (let i = 0; i < 2000; i++) {
  wide = (wide * wide + small) % modulus;
}
console.log(small, wide);
