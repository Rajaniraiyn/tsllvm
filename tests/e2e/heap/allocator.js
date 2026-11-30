const saved = [];
for (let index = 0; index < 1500; index++) {
  const label = "entry " + index;
  saved.push({ index, label });
}

const prefix = saved[0].label.repeat(128);
const extended = prefix + saved[1499].label;
console.log(saved.length, saved[0].label, saved[1023].index, saved[1499].label);
console.log(prefix.length, extended.length, extended.endsWith(saved[1499].label));
