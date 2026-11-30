function sumReads(record, count) {
  let checksum = record.x;
  for (let i = 0; i < count; i++) {
    checksum += record.x + i;
  }
  return checksum;
}

console.log(sumReads(Object.freeze({ x: 7 }), 1_000_000));
