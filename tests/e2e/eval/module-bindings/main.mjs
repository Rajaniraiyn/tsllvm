import { value as imported, bump } from "./counter.mjs";
import * as counter from "./counter.mjs";

export let pending = "ready";
const read = eval("() => imported");
console.log(read(), eval("counter.value"));
bump();
console.log(read(), eval("counter.value"));
try {
  eval("imported = 0");
} catch (error) {
  console.log(error.name, error.message);
}
