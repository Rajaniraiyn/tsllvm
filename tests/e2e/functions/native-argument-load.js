function wrap(seed) {
  return (first = seed++, second = seed++) => [first, second, seed];
}

const read = wrap(10);
console.log(...read());
console.log(...read(undefined, null));
console.log(...read(4));
console.log(...read(1, 2, 3));
console.log(...wrap(50)());
