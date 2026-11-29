const a = [1, , 3];
console.log(a.push(4, 5), a.pop(), a.shift(), a.unshift(7, 8), a);
console.log(a.slice(-4, -1), a.splice(1, 2, 6), a.concat([, 9], 10));
console.log(a.join("|"), [, null, undefined, [1, 2]].join("-"));
const b = [, undefined, NaN, -0, 10, undefined];
console.log(b.indexOf(undefined), b.lastIndexOf(undefined), b.lastIndexOf(undefined, undefined),
            b.includes(NaN), b.indexOf(NaN), [,].includes(undefined), [,].indexOf(undefined));
console.log(b.at(-2), b.at(Infinity), b.reverse(), b.fill("x", 2, -1));
let visited = "";
const sparse = [1, , 3, 4];
sparse.forEach((value, index, array) => {
  visited += index + ":" + value + " ";
  if (index === 0) {
    delete array[2];
    array.push(5);
  }
});
console.log(visited, sparse.map((value, index) => value * index), sparse.filter(value => value > 1));
console.log(sparse.reduce((acc, value) => acc + value, 0),
            sparse.reduceRight((acc, value) => acc + value, ""));
console.log(sparse.some(value => value === 4), sparse.every(value => value > 0));
console.log(sparse.find(value => value === undefined), sparse.findIndex(value => value === undefined),
            sparse.findLast(value => value > 1), sparse.findLastIndex(value => value === undefined));
console.log([3, 10, , 2, undefined, 1].sort());
const rows = [{ k: 2, id: "a" }, { k: 1, id: "b" }, { k: 2, id: "c" }];
console.log(rows.sort((x, y) => x.k - y.k).map(x => x.id));
console.log([1, [, 2, [3]], , 4].flat(2), [1, , 2].flatMap(x => [x, , x * 2]));
try {
  [,].reduce((x, y) => x + y);
} catch (e) {
  console.log(e.name, e.message);
}
const original = Array.prototype.push;
const target = [];
const replace = () => {
  Array.prototype.push = () => "replacement";
  return 4;
};
console.log(target.push(replace()), target, target.push(8));
target.saved = original;
console.log(target.saved(5), target);
delete Array.prototype.push;
console.log("push" in target);
Array.prototype.push = original;

const own = [1];
own.push = x => x * 2;
console.log(own.push(8), own);
delete own.push;
const keyed = "push";
console.log(own[keyed](8), own);
const unrelated = { push(x) { return x + 20; } };
console.log(unrelated.push(2));
const isArray = Array.isArray;
Array.isArray = () => "static replacement";
console.log(Array.isArray([]), isArray([]));
Array.isArray = isArray;

console.log(Array.prototype.push === [].push, Array.prototype.push.name, Array.prototype.push.length);
