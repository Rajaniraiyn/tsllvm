let turns = 0;
let checksum = 0;

function allocate() {
  const batch = [];
  for (let index = 0; index < 192; index++) {
    const buffer = new ArrayBuffer(4096);
    const bytes = new Uint8Array(buffer);
    bytes[0] = index;
    batch.push({ bytes, label: "buffer " + index });
  }
  const last = batch[191];
  checksum += last.bytes[0] + last.label.length;
  if (++turns < 128) setImmediate(allocate);
  else console.log(turns, checksum);
}

setImmediate(allocate);
