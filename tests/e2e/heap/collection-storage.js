const limit = process.argv[2] === "10x" ? 1280 : 128;
let turns = 0;
let checksum = 0;

function allocate() {
  const map = new Map();
  for (let key = 0; key < 8192; key++) map.set(key, key + turns);
  checksum += map.get(8191);
  if (++turns < limit) setImmediate(allocate);
  else console.log(turns, checksum);
}

setImmediate(allocate);
