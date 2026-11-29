const a = [, 1, ,];
console.log(a, a.length, 0 in a, 1 in a, 2 in a, a[0]);
a[0] = -0;
a[1] = 1.5;
a[2] = "tagged";
a[5] = undefined;
console.log(a, 4 in a, 5 in a);
console.log(delete a[1], 1 in a, a.length);
a["01"] = "ordinary";
a["-0"] = "string";
a[4294967295] = "limit";
a[4294967294] = 99;
console.log(a.length, a[4294967294], a[4294967295], a[-0], a["-0"], a["01"]);
a.length = 2;
a.length = "4";
console.log(a, 4294967294 in a, "length" in a, delete a.length);
for (const key in a) console.log(key);
try {
  a.length = 2.5;
} catch (e) {
  console.log(e.name, e.message, a.length);
}
let conversions = 0;
try {
  a.length = { valueOf() { return ++conversions === 1 ? 3 : 4; } };
} catch (e) {
  console.log(e.name, conversions, a.length);
}
Array.prototype[1] = "inherited";
const holes = Array(3);
console.log(holes, holes[1], 1 in holes, [...holes]);
delete Array.prototype[1];
console.log([1, ...[, 2], ...[], 3], [..."a😀"], Array.isArray(Array.prototype));
console.log(new Array(3), Array("3"), new Array(1, 2), [] instanceof Array);
console.log(Array.of(5), Array.from({ 0: "x", 2: "z", length: 3 }));
console.log(Array.from({ 0: "x", length: 2 }, (value, i) => value + i));
console.log(typeof Array, typeof Array.prototype, typeof Array.prototype.push);
const noniterable = [4, 5];
noniterable.__proto__ = null;
try {
  [...noniterable];
} catch (e) {
  console.log(e.name, e.message, noniterable.length, noniterable);
}
const growing = [3];
console.log(Array.from(growing, (value, index) => {
  if (index === 0) growing.push(4);
  return value * 2;
}));
const { 0: hole, length: restLength, ...rest } = [, 9];
console.log(hole, restLength, rest);
