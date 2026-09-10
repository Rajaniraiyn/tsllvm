import { add, magic as m } from "./imports_lib.ts";
import { Greeter } from "./imports_lib.ts";
import "./imports_lib.ts";
console.log(add(m, 0));
let g = new Greeter();
console.log(g.greet());
if (import.meta.main) {
  console.log("entry");
}
console.log(import.meta.url);
