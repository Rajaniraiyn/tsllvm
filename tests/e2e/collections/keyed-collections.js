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

const large = 170141183460469231731687303715884105729n;
const sameLarge = BigInt("170141183460469231731687303715884105729");
same.set(large, "bigint").set(1, "number").set(1n, "small bigint");
console.log(same.get(sameLarge), same.get(-sameLarge), same.get(1), same.get(1n));
console.log(new Set([large, sameLarge, -large, -sameLarge, 1, 1n]).size);

const sequence = new Set([1, 2, 3]);
const iterator = sequence.values();
console.log(iterator.next());
for (let i = 4; i < 100; i++) sequence.add(i);
for (let i = 1; i < 97; i++) sequence.delete(i);
sequence.add("end");
console.log([...iterator], [...sequence.entries()]);
console.log(Set.prototype.keys === Set.prototype.values);
console.log(Set.prototype.values === Set.prototype[Symbol.iterator]);

const promotion = new Map([[1, "first"], [2, "second"], [3, "third"]]);
const crossing = promotion.entries();
console.log(crossing.next().value);
promotion.set(4, "fourth").set(2, "revised").set("five", "fifth");
promotion.delete(1);
promotion.delete(3);
promotion.set(1, "last");
console.log([...crossing]);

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

const hookMap = new Map([[1, "first"], [2, "second"]]);
const iteratorPrototype = Object.getPrototypeOf(hookMap.entries());
const originalNext = iteratorPrototype.next;
let escaped;
iteratorPrototype.return = function () {
  escaped = this;
  return {};
};
for (const entry of hookMap) {
  console.log(entry);
  break;
}
console.log(escaped.next());
delete iteratorPrototype.return;

const seen = [];
for (const entry of hookMap) {
  iteratorPrototype.next = function () { return { done: true }; };
  seen.push(entry[0]);
}
console.log(seen, [...hookMap]);
iteratorPrototype.next = originalNext;

const display = new Map([[1, 2]]);
const displayEvents = [];
Object.defineProperty(display, "size", {
  get() { displayEvents.push("size"); return 1; },
});
Object.defineProperty(display, Symbol.iterator, {
  value: function () {
    displayEvents.push("iterator");
    return {
      next() { displayEvents.push("next"); return { value: [3, 4], done: false }; },
      return() { displayEvents.push("return"); return {}; },
    };
  },
});
console.log(display);
console.log(displayEvents.join("|"));
