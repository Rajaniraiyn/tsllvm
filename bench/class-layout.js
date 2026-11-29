class Record {
  kind = 1;
  a = 2;
  b = 3;
  c = 4;
  d = 5;
  e = 6;
  f = 7;
  g = 8;
  h = 9;
  constructor(i) {
    this.index = i;
  }
}

let checksum = 0;
for (let i = 0; i < 100_000; i++) {
  const record = new Record(i);
  checksum += record.index + record.h;
}
console.log(checksum);
