import { publish } from "./publish.mjs";

publish();
console.log(publishedByEval, globalThis.publishedByEval);
publishedByEval += 1;
console.log(globalThis.publishedByEval);
delete globalThis.publishedByEval;
console.log(typeof publishedByEval);

try {
  globalThis.eval('"use strict"; absentAtLookup = (globalThis.absentAtLookup = 4, 5)');
} catch (error) {
  console.log(error.name, error.message);
}
console.log(globalThis.absentAtLookup);
delete globalThis.absentAtLookup;

try {
  globalThis.eval('"use strict"; absentAfterRhs = (console.log("rhs"), 5)');
} catch (error) {
  console.log(error.name, error.message);
}
