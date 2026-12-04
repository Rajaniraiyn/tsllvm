// Delete-insert churn on tables of stable size: growth, in-place rehash and
// shrink must keep insertion order, membership and live iterators intact.
function digest(values) {
  let hash = 0;
  for (const value of values) hash = (hash * 31 + String(value).length + Number(String(value).replace(/\D/g, "") || 0)) % 1000003;
  return hash;
}

for (const live of [3, 7, 100, 1000]) {
  const map = new Map();
  const set = new Set();
  let removed = 0;
  for (let i = 0; i < live * 40; i++) {
    const key = i % 3 === 0 ? `k${i}` : i;
    map.set(key, i);
    set.add(key);
    if (map.size > live) {
      const oldest = map.keys().next().value;
      map.delete(oldest);
      set.delete(oldest);
      removed++;
    }
  }
  const keys = [...map.keys()];
  console.log(live, map.size, set.size, removed, keys[0], keys[keys.length - 1], digest(keys), digest(set));
  console.log(keys.every((key, i) => [...set][i] === key), map.has(keys[0]), map.has(-1));
}

// A live iterator survives rehashes caused by later insertions and deletions.
const map = new Map();
for (let i = 0; i < 64; i++) map.set(i, i);
const seen = [];
let n = 64;
for (const [key] of map) {
  seen.push(key);
  if (key % 2 === 0) map.delete(key + 1);
  if (n < 400) map.set(n++, 0);
  map.delete(key);
}
console.log(seen.length, map.size, seen.slice(0, 6).join(","), seen.slice(-3).join(","));

// Shrinking to a few entries and growing again keeps the order.
const shrink = new Map();
for (let i = 0; i < 2000; i++) shrink.set(`s${i}`, i);
for (let i = 0; i < 1995; i++) shrink.delete(`s${i}`);
for (let i = 0; i < 10; i++) shrink.set(`t${i}`, i);
console.log(shrink.size, [...shrink.keys()].join(" "));
