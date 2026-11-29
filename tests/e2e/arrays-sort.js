// A comparator can observe the order of comparisons and mutate its receiver.
const values = [];
let seed = 7711;
for (let i = 0; i < 321; i++) {
  seed = (seed * 1664525 + 1013904223) >>> 0;
  values.push(seed % 127);
}
let calls = 0;
let trace = 0;
values.sort((a, b) => {
  calls++;
  trace = (trace * 31 + a * 257 + b) >>> 0;
  if (calls === 2) values[0] = -1000;
  return a - b;
});
console.log(calls, trace, values.slice(0, 5), values.slice(-5));

const repeated = [];
for (let i = 0; i < 260; i++) {
  repeated.push({ rank: (37 * i) % 11, index: i });
}
repeated.sort((a, b) => a.rank - b.rank);
console.log(repeated.filter(x => x.rank === 3).slice(0, 7).map(x => x.index));

let converted = "";
const list = [
  { toString() { converted += "a"; return "10"; } },
  { toString() { converted += "b"; return "2"; } },
  ,
  undefined,
  { toString() { converted += "c"; return "1"; } },
];
list.sort();
console.log(converted, list.join("|"), 4 in list);
