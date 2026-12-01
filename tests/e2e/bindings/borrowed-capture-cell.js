function update(initial) {
  let sum = initial;
  for (let i = 0; i < 10; i++) {
    const delta = i + 1;
    (() => {
      ((amount) => { sum += amount; })(delta);
    })();
  }
  return sum;
}
console.log(update(0), update(-5));

function escapes(initial) {
  let value = initial;
  return (() => () => ++value)();
}
const first = escapes(4);
const second = escapes(20);
console.log(first(), first(), second(), first());

function readDuringWrite(value) {
  const before = (() => (() => value)())();
  value++;
  const after = (() => (() => value)())();
  return before + after;
}
console.log(readDuringWrite(9), readDuringWrite(3.25));
