const _ = require("lodash");
const scale = Number(process.argv[2] ?? 1);
let checksum = 0;
for (let i = 0; i < 300 * scale; i++) {
  const rows = _.times(1000, (j) => ({ id: j, group: `g${(j * 7 + i) % 13}`, value: (j * 31 + i) % 997, tags: [`t${j % 5}`] }));
  const grouped = _.mapValues(_.groupBy(rows, "group"), (list) => _.sumBy(list, "value"));
  const top = _.take(_.orderBy(rows, ["value", "id"], ["desc", "asc"]), 10);
  checksum = (checksum + _.sum(_.values(grouped)) + _.sumBy(top, "id") + _.uniq(_.flatMap(rows, "tags")).length) % 1_000_000_007;
}
console.log("iterations", 300 * scale, checksum);
