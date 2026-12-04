const R = require("ramda");
const people = [{ name: "ada", age: 36 }, { name: "bob", age: 25 }, { name: "cy", age: 41 }];
console.log(R.pipe(R.filter(R.propSatisfies(R.gt(R.__, 30), "age")), R.map(R.prop("name")))(people));
console.log(R.sortBy(R.prop("age"), people).map(R.prop("name")), R.groupBy((p) => (p.age > 30 ? "old" : "young"), people));
const add3 = R.curry((a, b, c) => a + b + c);
console.log(add3(1)(2)(3), R.lensPath(["a", "b"]) && R.set(R.lensPath(["a", "b"]), 5, {}), R.range(0, 5), R.uniqBy(Math.abs, [-1, 1, 2]));
console.log(R.evolve({ age: R.inc }, people[0]), R.mergeDeepRight({ a: { b: 1 } }, { a: { c: 2 } }), R.zipObj(["a", "b"], [1, 2]));
