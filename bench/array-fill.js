// Arrays filled the way library helpers build results: `Array(n)` then index
// stores into holes, appends at `length`, and Array.prototype.push.
let checksum = 0;
for (let round = 0; round < 400; round++) {
  const n = 1000 + (round & 7);
  const mapped = Array(n);
  for (let i = 0; i < n; i++) mapped[i] = (i * 31 + round) % 997;
  const appended = [];
  for (let i = 0; i < n; i++) appended[appended.length] = mapped[i] + 1;
  const pushed = [];
  for (let i = 0; i < n; i += 2) pushed.push(appended[i], appended[i + 1]);
  checksum = (checksum + mapped[n - 1] + appended[n >> 1] + pushed.length + pushed[n - 1]) % 1_000_000_007;
}
console.log(checksum);
