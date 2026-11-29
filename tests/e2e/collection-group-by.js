const symbol = Symbol("group");
const object = Object.groupBy(["a", "b", "c", "d"], (value, index) => {
  if (index === 0) return "__proto__";
  if (index === 1) return symbol;
  return index === 2 ? 2 : "2";
});
console.log(Object.getPrototypeOf(object) === null, Object.keys(object));
console.log(object.__proto__, object[symbol], object[2]);
const identity = {};
const grouped = Map.groupBy([0, -0, NaN, NaN, 1, 2], value =>
  value > 0 ? identity : value
);
console.log(grouped.size, grouped.get(-0), grouped.get(NaN), grouped.get(identity));
console.log(1 / grouped.keys().next().value);
console.log(Object.groupBy("a💡a", value => value));
const input = {
  [Symbol.iterator]() {
    return {
      next() { return { value: "item", done: false }; },
      return() { console.log("groupBy closed"); return {}; },
    };
  },
};
try { Map.groupBy(input, () => { throw "callback"; }); } catch (e) { console.log("" + e); }
try {
  Object.groupBy(input, () => ({ [Symbol.toPrimitive]() { throw "key"; } }));
} catch (e) { console.log("" + e); }
try { Object.groupBy(null, 0); } catch (e) { console.log(e.name, e.message); }
try { Map.groupBy([], 0); } catch (e) { console.log(e.name, e.message); }

const map = new Map();
console.log(map.getOrInsert(-0, 10), map.getOrInsert(0, 20));
console.log(map.getOrInsertComputed(1, key => {
  map.set(key, 30);
  return 40;
}), map.get(1));
