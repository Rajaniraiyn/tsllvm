import stringify, { "module.exports" as commonjsExports } from "fast-json-stable-stringify";
import * as namespace from "fast-json-stable-stringify";

console.log(stringify === commonjsExports, stringify === namespace.default);
console.log(stringify({ results: [{ score: 7, name: "Ada" }, { score: 4, name: "Grace" }], count: 2 }));
