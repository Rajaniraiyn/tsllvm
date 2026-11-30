const source = [3, , 1, undefined];
Object.defineProperty(source, "constructor", { get() { throw new Error("species"); } });
console.log(source.toReversed().join("|"), Object.keys(source.toReversed()).join(","));
console.log(source.toSorted((a, b) => a - b).join("|"), Object.keys(source.toSorted()).join(","));
console.log(source.toSpliced(1, 2, 5, 6, 7).join("|"));
console.log(source.toSpliced().length, source.toSpliced(1).length, source.toSpliced(1, undefined).length);
console.log(source.with(-2, 5).join("|"), Object.keys(source.with(-2, 5)).join(","));
console.log(source.length, Object.keys(source).join(","));

const accesses = [];
const arrayLike = new Proxy({ 0: "a", 2: "c", length: 3 }, {
  get(target, key) {
    accesses.push(key);
    return target[key];
  },
  has() { throw new Error("has"); },
});
console.log(Array.prototype.toReversed.call(arrayLike).join("|"), accesses.join(","));
accesses.length = 0;
console.log(Array.prototype.with.call(arrayLike, 0, "x").join("|"), accesses.join(","));
accesses.length = 0;
console.log(Array.prototype.toSpliced.call(arrayLike, 1, 1).join("|"), accesses.join(","));
console.log(Array.prototype.toReversed.call("abc").join(""));

try { source.with(9.5, 0); } catch (error) { console.log(error.name, error.message); }
try { Array.prototype.toSpliced.call({ length: 2 ** 32 }); } catch (error) { console.log(error.name, error.message); }
try { Array.prototype.toSorted.call(null, 7); } catch (error) { console.log(error.name, error.message); }

const unscopables = Array.prototype[Symbol.unscopables];
console.log(Object.getPrototypeOf(unscopables) === null, unscopables.toReversed,
  unscopables.toSorted, unscopables.toSpliced, unscopables.with);
const saved = Array.prototype.toReversed;
Array.prototype.toReversed = () => "wrapped";
console.log(source.toReversed(), saved.call(source).join("|"));
