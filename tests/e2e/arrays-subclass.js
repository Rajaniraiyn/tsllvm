class Items extends Array {
  add(x) {
    return super.push(x * 2);
  }
}
const values = new Items(1, 2);
console.log(values.add(4), values, values instanceof Items, values instanceof Array, Array.isArray(values));
console.log(values.map(x => x + 1), values.slice(1), values.splice(1, 1), Items.of(3));
console.log(Items.from({0: 6, length: 2}));

class Indexed extends Array {
  [4] = "field";
}
console.log(new Indexed(2), new Indexed(2).length, 3 in new Indexed(2));

class InvalidLengthField extends Array {
  length = 1;
}
try {
  new InvalidLengthField();
} catch (e) {
  console.log(e.name, e.message);
}
