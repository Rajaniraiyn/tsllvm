const array = [];
let index = 1;
for (let value = 1; value <= 24; value++) {
  array[index] = value;
  index += Math.floor(index * 2 / 3) + 3;
}

const keys = Object.keys(array);
const last = keys[keys.length - 1];
console.log(array.length, keys.length, last);
console.log(keys.map(key => array[key]).join(","));
console.log(0 in array, 2 in array, last in array);

array.length = Number(keys[11]) + 1;
console.log(array.length, Object.keys(array).length, last in array);
