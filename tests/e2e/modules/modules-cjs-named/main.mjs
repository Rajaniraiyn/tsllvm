import * as original from "./descriptors.cjs";
import aggregated, { left, right } from "./aggregated.cjs";
import number, { constructor } from "./primitive.cjs";
import { left as babel } from "./babel.cjs";
import * as copied from "./dynamic-copy.cjs";

console.log(Object.keys(original).join(","));
console.log(original.z, original.a, original.failed, original.hidden);
console.log(original.default === original["module.exports"], original.direct);
console.log(left, right, aggregated.left, aggregated.right);
console.log(number, constructor);
console.log(babel, Object.hasOwn(copied, "left"), copied.default.left);
