import * as original from "./descriptors.cjs";
import aggregated, { left, right } from "./aggregated.cjs";
import number, { constructor } from "./primitive.cjs";

console.log(Object.keys(original).join(","));
console.log(original.z, original.a, original.failed, original.hidden);
console.log(original.default === original["module.exports"], original.direct);
console.log(left, right, aggregated.left, aggregated.right);
console.log(number, constructor);
