const _ = require("lodash");
const orders = _.range(1, 41).map((i) => ({
  id: i, customer: ["ada", "bob", "cy", "dee"][i % 4], total: (i * 37) % 101, tags: i % 3 ? ["a"] : ["a", "b"],
}));
const byCustomer = _.groupBy(orders, "customer");
console.log(_.mapValues(byCustomer, (list) => _.sumBy(list, "total")));
console.log(_.orderBy(orders, ["total", "id"], ["desc", "asc"]).slice(0, 5).map((o) => o.id));
console.log(_.chunk(_.range(10), 3), _.uniq(_.flatMap(orders, "tags")));
console.log(_.merge({ a: { b: 1 } }, { a: { c: [1, 2] } }), _.cloneDeep({ x: [{ y: 1 }] }));
console.log(_.template("Hello <%= name %>, you have <%- n %> items")({ name: "ada", n: "<3>" }));
console.log(_.debounce, typeof _.memoize(Math.sqrt), _.camelCase("Foo Bar-baz"), _.kebabCase("fooBarBaz"));
console.log(_.isEqual({ a: [1, { b: 2 }] }, { a: [1, { b: 2 }] }), _.get(orders, "[3].tags[0]"), _.zip([1, 2], ["a", "b"]));
