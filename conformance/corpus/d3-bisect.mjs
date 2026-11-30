import bisect, { bisectCenter, bisectLeft } from "./src/bisect.js";
import bisector from "./src/bisector.js";

const samples = [0, 4, 4, 10, 22];
console.log(bisectLeft(samples, 4), bisect(samples, 4), bisectCenter(samples, 8));
console.log(bisectLeft(samples, NaN), bisect(samples, 25, 1, 4));

const records = [{ time: 2 }, { time: 9 }, { time: 12 }];
const byTime = bisector((record) => record.time);
console.log(byTime.left(records, 9), byTime.right(records, 9), byTime.center(records, 11));

const descending = bisector((sample, target) => target - sample);
console.log(descending.left([22, 10, 4, 4, 0], 4));
