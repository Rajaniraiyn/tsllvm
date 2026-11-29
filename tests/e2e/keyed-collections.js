const map = new Map([["a", 1], ["b", 2]]);
console.log(map, new Set([1]), new Map(), new Set());
map.set("a", 10);
const entries = map.entries();
const keys = map.keys();
console.log(entries.next(), keys.next());
map.delete("a");
map.delete("b");
map.set("c", 3);
map.set("a", 4);
console.log(entries.next(), keys.next());
map.clear();
map.set("d", 5);
console.log(entries.next(), entries.next());
map.set("e", 6);
console.log(entries.next(), [...keys], [...map], [...map.values()]);
for (const [key, value] of map) console.log(key, value);
console.log(Map.prototype[Symbol.iterator] === Map.prototype.entries);

const same = new Map();
same.set(-0, "zero").set(NaN, "nan").set(0 / 0, "updated");
same.set("a" + "b", 1).set("ab", 2);
const a = {};
const b = {};
same.set(a, 3).set(b, 4);
console.log(same.size, 1 / same.keys().next().value, same.get(0), same.get(NaN));
console.log(same.get("ab"), same.get(a), same.has({}), same.delete(b), same.delete(b));

const sequence = new Set([1, 2, 3]);
const iterator = sequence.values();
console.log(iterator.next());
for (let i = 4; i < 100; i++) sequence.add(i);
for (let i = 1; i < 97; i++) sequence.delete(i);
sequence.add("end");
console.log([...iterator], [...sequence.entries()]);
console.log(Set.prototype.keys === Set.prototype.values);
console.log(Set.prototype.values === Set.prototype[Symbol.iterator]);
const recursive = new Map();
recursive.set(recursive, recursive);
console.log(recursive);

const walk = new Map([[1, "one"], [2, "two"]]);
walk.forEach(function (value, key, owner) {
  console.log(this, value, key, owner === walk);
  if (key === 1) {
    walk.clear();
    walk.set(3, "three");
  }
}, "receiver");

class TestMap extends Map {
  set(key, value) {
    console.log("adder", key, value);
    return super.set(key, value + 1);
  }
}
const subclass = new TestMap([[8, 9]]);
console.log(subclass instanceof Map, subclass.get(8), TestMap[Symbol.species] === TestMap);
const oldSet = Map.prototype.set;
Map.prototype.set = function (k, v) {
  return oldSet.call(this, k + "!", v);
};
const replaced = new Map([["mutable", 1]]);
Map.prototype.set = oldSet;
console.log(replaced);

const invalid = {
  [Symbol.iterator]() {
    return {
      next() { return { value: 1, done: false }; },
      return() { console.log("constructor closed"); throw "ignored"; },
    };
  },
};
try {
  new Map(invalid);
} catch (e) {
  console.log(e.name, e.message);
}
try {
  Map();
} catch (e) {
  console.log(e.name, e.message);
}
try {
  Map.prototype.get.call(new Set(), "x");
} catch (e) {
  console.log(e.name, e.message);
}
