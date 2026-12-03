const retained = [];
let checksum = 0;
for (let i = 0; i < 30_000; ++i) {
  const map = new Map();
  const set = new Set();
  map.set("a", i).set("b", 1).set("c", 2).set("d", 3);
  set.add(i).add(i + 1).add(i + 2).add(i + 3);
  map.delete("b");
  map.set("e", i);
  set.delete(i + 2);
  set.add(i + 4);
  retained.push(map, set);
  checksum += map.get("a") + map.get("e") + Number(set.has(i + 4));
}
console.log(checksum, retained.length);
