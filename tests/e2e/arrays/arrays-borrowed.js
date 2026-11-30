const p = Array.prototype;
const text = "x𝄞\ud800";
console.log(text[1].charCodeAt(0), p.at.call(text, 2).charCodeAt(0), { ...text }[3].charCodeAt(0));
const like = { 0: "x", 2: "z", length: 3 };
console.log(p.join.call(like, "-"));
console.log(p.slice.call(like, 0));
console.log(p.push.call(like, "end"), like);
console.log(p.shift.call(like), like);
console.log(p.map.call(like, function (value, index, source) {
  return this.prefix + value + index + (source === like);
}, { prefix: "#" }));

function Result(length) {
  this.originalLength = length;
}
console.log(Array.of.call(Result, 3, 4));
console.log(Array.from.call(Result, { 0: 7, length: 2 }));

const a = [];
const push = Array.prototype.push;
Array.prototype.push = function (value) {
  return push.call(this, value * 2);
};
console.log(a.push(4), a);
Array.prototype.push = push;
try {
  p.map.call(null, () => 0);
} catch (e) {
  console.log(e.name, e.message);
}
try {
  [].filter(3);
} catch (e) {
  console.log(e.name, e.message);
}
try {
  [1].forEach(() => { throw 12; });
} catch (e) {
  console.log(e === 12);
}
try {
  p.toString.call(null);
} catch (e) {
  console.log(e.name, e.message);
}
