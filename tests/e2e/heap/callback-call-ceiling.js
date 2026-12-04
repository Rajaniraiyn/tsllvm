// Rows built by a callback inside a library method, like lodash's `_.times`.
const library = {
  times(count, make) {
    const out = [];
    for (let index = 0; index < count; index++) out.push(make(index));
    return out;
  },
  sumBy(list, key) {
    let sum = 0;
    for (const item of list) sum += item[key];
    return sum;
  },
};

const scale = process.argv[2] === "10x" ? 10 : process.argv[2] === "1x" ? 1 : 0.01;
let checksum = 0;
for (let round = 0; round < 300 * scale; round++) {
  const rows = library.times(1000, (index) => ({ id: index, group: `g${(index * 7 + round) % 13}`, tags: [`t${index % 5}`] }));
  checksum = (checksum + library.sumBy(rows, "id")) % 1_000_000_007;
}
console.log(checksum);
