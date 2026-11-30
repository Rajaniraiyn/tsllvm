function* labels(first) {
  let value = { label: "held " + first };
  const read = () => value.label;
  value = { label: read() + "!" };
  yield first + 0.25;
  return read();
}

const iterator = labels(8);
console.log(iterator.next().value);
console.log(iterator.next().value, iterator.next().done);
