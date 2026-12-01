const retained = new ArrayBuffer(5 * 1024 * 1024);
const keep = new Uint8Array(retained);
keep[0] = 23;
keep[keep.length - 1] = 42;

let total = 0;
for (let i = 0; i < 2048; ++i) {
  const scratch = { data: new ArrayBuffer(8192), index: i };
  total += scratch.data.byteLength + (scratch.index & 1);
}
console.log(total, keep[0], keep[keep.length - 1]);
