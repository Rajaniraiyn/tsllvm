function* staged() {
  let count = 1;
  const bump = () => ++count;
  yield bump;
  return [count, 2.5 + (yield "number"), "\ud800" === (yield "string")];
}

const iterator = staged();
const bump = iterator.next().value;
console.log(bump(), bump());
console.log(iterator.next());
console.log(iterator.next(3));
console.log(iterator.next("\ud800"));

async function acrossAwait() {
  return 7 + (await Promise.resolve(5));
}
acrossAwait().then(value => console.log(value));
