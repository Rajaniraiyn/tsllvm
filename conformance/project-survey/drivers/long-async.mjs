const scale = Number(process.argv[2] ?? 1);
const cache = new Map();
async function fetchItem(key) {
  await null;
  if (cache.has(key)) return cache.get(key);
  const value = { key, payload: `v${key}`.repeat(4), at: key % 97 };
  cache.set(key, value);
  if (cache.size > 1000) cache.delete(cache.keys().next().value);
  return value;
}
async function main() {
  let checksum = 0;
  for (let i = 0; i < 20000 * scale; i++) {
    const batch = await Promise.all(Array.from({ length: 8 }, (_, j) => fetchItem((i * 8 + j) % 5000)));
    checksum = (checksum + batch.reduce((sum, item) => sum + item.at + item.payload.length, 0)) % 1_000_000_007;
  }
  console.log("batches", 20000 * scale, checksum, cache.size);
}
main();
