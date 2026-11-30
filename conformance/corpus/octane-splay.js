// Drive Octane's tree with fixed inputs so the result is independent of timing and RNG.
const tree = new SplayTree();
for (let index = 0; index < 96; index++) {
  const key = (index * 37) % 97;
  tree.insert(key, key * key);
}
console.log(tree.find(37).value, tree.findGreatestLessThan(45).key);
console.log(tree.remove(37).value, tree.find(37) === null);
const keys = tree.exportKeys();
console.log(keys.length, keys.join(","));
