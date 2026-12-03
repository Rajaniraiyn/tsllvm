// difftest: test262-host

const direct = new ArrayBuffer(8);
$262.detachArrayBuffer(direct);
const detach = $262.detachArrayBuffer;
const other = new ArrayBuffer(8);
detach(other);
console.log(direct.byteLength, other.byteLength);
