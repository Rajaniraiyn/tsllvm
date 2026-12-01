function box(value) {
  return (inner => inner)(value);
}

console.log(box(7), box('seven'));
console.log((value => value)('abc'), (flag => !flag)(true));
