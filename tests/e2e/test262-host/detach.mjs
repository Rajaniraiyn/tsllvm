// difftest: test262-host

console.log($262.global === globalThis);
const buffer = new ArrayBuffer(8, { maxByteLength: 16 });
const view = new Uint8Array(buffer);
view[0] = 41;
const detach = $262.detachArrayBuffer;

try {
  detach(buffer, undefined);
} catch (error) {
  console.log(error instanceof TypeError, view[0]);
}
console.log(detach(buffer), buffer.detached, view.length, view[0]);
console.log(detach(buffer), buffer.byteLength);

try {
  detach(new SharedArrayBuffer(8));
} catch (error) {
  console.log(error instanceof TypeError);
}
