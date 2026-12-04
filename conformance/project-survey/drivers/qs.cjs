const qs = require("qs");
const parsed = qs.parse("a[b][c]=1&a[d][]=2&a[d][]=3&e=x%20y&f[0][g]=h&flag");
console.log(JSON.stringify(parsed));
console.log(qs.stringify({ a: { b: [1, 2], c: "x y" }, d: null, e: undefined }, { encodeValuesOnly: true }));
console.log(qs.stringify({ a: [1, 2] }, { arrayFormat: "brackets" }), qs.stringify({ a: [1, 2] }, { arrayFormat: "repeat" }));
console.log(JSON.stringify(qs.parse("?x=1&y=2", { ignoreQueryPrefix: true })), JSON.stringify(qs.parse("a.b=c", { allowDots: true })));
