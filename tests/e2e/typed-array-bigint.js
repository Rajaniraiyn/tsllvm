const bytes = new ArrayBuffer(16);
const data = new DataView(bytes);
data.setBigUint64(0, (1n << 64n) - 1n, true);
data.setBigInt64(8, -(1n << 63n), true);
const signed = new BigInt64Array(bytes);
const unsigned = new BigUint64Array(bytes);
console.log(signed, unsigned);
console.log(data.getBigInt64(0, true), data.getBigUint64(8, true));
console.log(data.getBigUint64(8));
const wrapped = BigInt64Array.of(1n << 72n, -1n, (1n << 63n) + 1n, 2n);
console.log(wrapped.toSorted().join(), wrapped.with(-1, 1n).join());
console.log(wrapped.map(x => x * 2n).filter(x => x > 0n).reduce((a, b) => a + b, 0n));
unsigned.set(new BigInt64Array([-3n]), 1);
console.log(unsigned[1], unsigned.includes((1n << 64n) - 3n));
let calls = 0;
try {
  unsigned[99] = { valueOf() { calls++; return 1; } };
} catch (error) {
  console.log(error.name, error.message, calls);
}
try {
  new Float64Array(unsigned);
} catch (error) {
  console.log(error.name, error.message);
}
for (const item of BigUint64Array.from([1n, 10n], x => x + 1n)) {
  console.log(item);
}
