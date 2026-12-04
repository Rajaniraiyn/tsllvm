// A bounded Map and Set of about 1,000 live entries: every insertion of a new
// key deletes the oldest one, as in an LRU cache. Deleted buckets accumulate
// while the live count stays constant.
const map = new Map();
const set = new Set();
let checksum = 0;
for (let i = 0; i < 400_000; i++) {
  const key = (i * 7919) % 1_000_003;
  if (!map.has(key)) {
    map.set(key, i);
    if (map.size > 1000) map.delete(map.keys().next().value);
  }
  set.add(i);
  if (set.size > 1000) set.delete(i - 1000);
  checksum = (checksum + map.size + set.size + (map.get(key) & 255)) % 1_000_000_007;
}
console.log(checksum, map.size, set.size);
