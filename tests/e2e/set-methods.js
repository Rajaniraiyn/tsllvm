const a = new Set([3, 1, 2, NaN, -0]);
const b = new Set([2, 3, 4, NaN, 0]);
console.log([...a.union(b)], [...a.intersection(b)], [...a.difference(b)]);
console.log([...a.symmetricDifference(b)], a.isSubsetOf(b), a.isSupersetOf(b));
console.log(a.isDisjointFrom(b), a.isDisjointFrom(new Set([8])));
console.log(new Set([2]).isSubsetOf(a), a.isSupersetOf(new Set([2])));
console.log([...a.intersection(new Map([[2, "two"], [3, "three"]]))]);

const calls = [];
const setLike = {
  get size() { calls.push("get size"); return { valueOf() { calls.push("coerce size"); return 2.9; } }; },
  get has() { calls.push("get has"); return function (v) { calls.push(v); return false; }; },
  get keys() {
    calls.push("get keys");
    return function () { calls.push(this === setLike); return [2, 3, 2].values(); };
  },
};
console.log([...a.intersection(setLike)], calls.join("|"));
console.log([...new Set([2]).intersection(setLike)], calls.join("|"));

const receiver = new Set([1, 2, 3]);
const snapshot = receiver.difference({
  size: 0,
  has() { throw "unexpected has"; },
  keys() { receiver.clear(); receiver.add(7); return [2].values(); },
});
console.log([...snapshot], [...receiver]);
const afterOpen = receiver.union({
  size: 0,
  has() { throw "unexpected has"; },
  keys() { receiver.add(8); return [9].values(); },
});
console.log([...afterOpen], [...receiver]);
const visited = new Set([1, 2]);
const result = visited.intersection({
  size: Infinity,
  has(key) {
    if (key === 1) { visited.delete(2); visited.add(3); }
    return true;
  },
  keys() { throw "unexpected keys"; },
});
console.log([...result]);

const other = {
  size: 1,
  has() { throw "unexpected has"; },
  keys() {
    return {
      next() { return { value: 9, done: false }; },
      return() { console.log("set-like closed"); return {}; },
    };
  },
};
console.log(receiver.isSupersetOf(other));
const disjoint = {
  size: 0,
  has() { throw "unexpected has"; },
  keys() {
    return {
      next() { return { value: 7, done: false }; },
      return() { throw "close threw"; },
    };
  },
};
try { receiver.isDisjointFrom(disjoint); } catch (e) { console.log("" + e); }
for (const bad of [null, {}, { size: -1.9 }, { size: 2n }, { size: 1, has: 3 }, { size: 1, has() {} }]) {
  try { receiver.union(bad); } catch (e) { console.log(e.name, e.message); }
}
