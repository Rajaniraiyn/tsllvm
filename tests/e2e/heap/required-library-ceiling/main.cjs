// Garbage made inside a required CommonJS package, like long-lodash (#716).
const library = require("./library.cjs");

const scale = process.argv[2] === "10x" ? 10 : process.argv[2] === "1x" ? 1 : 0.01;
let checksum = 0;
for (let round = 0; round < 300 * scale; round++) {
  const rows = library.times(1000, (index) => ({ id: index, group: `g${(index * 7 + round) % 13}` }));
  checksum = (checksum + Object.keys(library.groupBy(rows, "group")).length + rows.length) % 1_000_000_007;
}
console.log(checksum);
