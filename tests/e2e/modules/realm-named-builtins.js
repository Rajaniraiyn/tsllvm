const DateType = Date;
const Bytes = Uint8Array;
console.log(new DateType(0).toISOString(), new Bytes(1).buffer.byteLength);
