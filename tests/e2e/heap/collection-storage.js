let turns = 0;
let checksum = 0;

function allocate() {
  const map = new Map();
  for (let key = 0; key < 8192; key++) map.set(key, key + turns);
  checksum += map.get(8191);
  if (++turns < 128) setImmediate(allocate);
  else console.log(turns, checksum);
}

setImmediate(allocate);
