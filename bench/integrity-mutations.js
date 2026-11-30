function sumChanges(record, count) {
  let checksum = record.x;
  const descriptor = { value: 0 };
  for (let i = 0; i < count; i++) {
    descriptor.value = i;
    Object.defineProperty(record, "x", descriptor);
    checksum += record.x;
  }
  return checksum;
}

console.log(sumChanges(Object.seal({ x: 7 }), 100_000));
