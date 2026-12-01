import { value, increment } from "./value.ts";
import common from "./common.ts";
import { current, refresh } from "./detected.js";

type Count = number;
interface Counts {
  initial: Count;
  common: Count;
}
const counts: Counts = { initial: value, common };
console.log(counts.initial, counts.common);
increment();
console.log(value);
console.log(current);
refresh();
console.log(current);
