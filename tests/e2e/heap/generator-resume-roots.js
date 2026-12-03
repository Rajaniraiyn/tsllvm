function* produce() {
  const held = { marker: "sync spill" };
  const input = yield 0;
  let total = 0;
  for (let i = 0; i < 16; i++) {
    const item = { buffer: new ArrayBuffer(4096), offset: i };
    total += item.buffer.byteLength + item.offset;
  }
  return [held.marker, input.marker, total].join(" ");
}

function runSync() {
  const key = { marker: "caller" };
  const map = new WeakMap([[key, { marker: "ephemeron" }]]);
  const iterator = produce();
  const next = iterator.next;
  iterator.next = () => ({ value: "patched" });
  console.log(iterator.next().value);
  iterator.next = next;
  iterator.next();
  const result = iterator.next({ marker: "input" });
  console.log(key.marker, map.get(key).marker, result.value);
}

async function* produceAsync() {
  const held = { marker: "async spill" };
  const input = await Promise.resolve({ marker: "input" });
  let total = 0;
  for (let i = 0; i < 16; i++) {
    const item = { buffer: new ArrayBuffer(4096), offset: i };
    total += item.buffer.byteLength + item.offset;
  }
  yield [held.marker, input.marker, total].join(" ");
}

if (process.argv[2] === "async") {
  produceAsync().next().then(result => console.log(result.value));
} else {
  runSync();
}
