const anchor = { text: "survives" };
let checksum = 0;

for (let index = 0; index < 32_768; index++) {
  const item = { data: new ArrayBuffer(4096), label: "iteration " + index };
  checksum += item.data.byteLength + item.label.length;
}

console.log(anchor.text, checksum);
