class Record {
  kind: number = 1;
  a: number = 2;
  b: number = 3;
  c: number = 4;
  d: number = 5;
  e: number = 6;
  f: number = 7;
  g: number = 8;
  h: number = 9;
  declare index: number;
  constructor(i: number) {
    this.index = i;
  }
}

let checksum: number = 0;
for (let i: number = 0; i < 100_000; i++) {
  const record: Record = new Record(i);
  checksum += record.index + record.h;
}
console.log(checksum);
