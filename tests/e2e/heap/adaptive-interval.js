const retained = new ArrayBuffer(5 * 1024 * 1024);
const keep = new Uint8Array(retained);
keep[0] = 23;
keep[keep.length - 1] = 42;

let total = 0;
for (let i = 0; i < 2048; ++i) {
  const scratch = new ArrayBuffer(8192);
  total += scratch.byteLength;
}
setImmediate(() => console.log(total, keep[0], keep[keep.length - 1]));
