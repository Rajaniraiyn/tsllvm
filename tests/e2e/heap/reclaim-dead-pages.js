const live = { data: new ArrayBuffer(4096) };
let bytes = 0;
for (let i = 0; i < 1500; ++i) {
  const dead = new ArrayBuffer(4096 + i % 8);
  bytes += dead.byteLength;
}
console.log(live.data.byteLength, bytes);
