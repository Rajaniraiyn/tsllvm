const roots = [];
for (let i = 0; i < 257; ++i) {
  roots.push({ label: 'live ' + i, last: null });
}
for (let i = 0; i < 100000; ++i) {
  roots[i % roots.length].last = { index: i };
}

let checksum = 0;
for (let i = 0; i < roots.length; ++i) {
  checksum += roots[i].last.index;
}
console.log(roots[0].label, roots[256].label, checksum);
