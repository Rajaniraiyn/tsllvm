const packed = [];
for (let i = 0; i < 130; i++) packed.push(i);
console.log(packed);

const holey = [];
for (let i = 0; i < 130; i++) {
  holey.push("wide entries disable column grouping");
}
delete holey[99];
holey.extra = true;
holey[Symbol("extra")] = 42;
console.log("%o", holey);
const keys = Object.keys(holey);
console.log(keys.length, keys[98], keys[99], keys[128], keys[129]);
