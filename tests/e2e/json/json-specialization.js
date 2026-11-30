let updates = 0;
function tick() { return ++updates; }
console.log(JSON.stringify({z: +tick(), 12: null, 2: "two", z: +tick(), omit: void tick()}), updates);
console.log(JSON.stringify({}));
const nested = {
  toJSON(key) { return {key, n: updates}; },
};
const skip = () => 1;
console.log(JSON.stringify({nested, missing: skip, data: [true, "x"]}));

console.log(JSON.parse(" \n 1.234e2  "), 1 / JSON.parse("-0"), JSON.parse("1e999"));
console.log(JSON.parse('{"x":1,"x":7,"__proto__":8}').x);
console.log(JSON.parse('{"__proto__":1}').__proto__, JSON.parse('[1,2]')[1], JSON.parse('[1,2]').length);

({}).__proto__.toJSON = () => "through prototype";
console.log(JSON.stringify({x: "fast shape, observable prototype"}));
delete ({}).__proto__.toJSON;
console.log(JSON.stringify({x: "fast again"}));

const first = JSON.parse('{"x":1}');
const second = JSON.parse('{"x":1}');
first.x = 2;
console.log(first.x, second.x, first === second);
