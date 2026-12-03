async function run() {
  const key = { marker: "spilled" };
  const map = new WeakMap();
  map.set(key, { marker: "ephemeron" });
  const input = await Promise.resolve({ marker: "delivered" });
  let total = 0;
  for (let index = 0; index < 16; index++) {
    const buffer = { bytes: new ArrayBuffer(4096) };
    total += buffer.bytes.byteLength;
  }
  return [key.marker, map.get(key).marker, input.marker, total];
}

run().then(result => console.log(result.join(" ")));
