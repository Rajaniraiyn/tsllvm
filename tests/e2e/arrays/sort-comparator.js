let conversions = 0;
function compare(left, right) {
  return {
    valueOf() {
      conversions++;
      return left - right;
    },
  };
}

const array = [9, 2];
const typed = new Int32Array([9, 2]);
console.log(array.toSorted(compare).join(), typed.toSorted(compare).join());
console.log(array.sort(compare).join(), typed.sort(compare).join(), conversions);

for (const method of [Array.prototype.sort, Int32Array.prototype.sort]) {
  try {
    Reflect.apply(method, null, [true]);
  } catch (error) {
    console.log(error.name, error.message);
  }
}
