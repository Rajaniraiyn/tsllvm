const anchor = { text: "survives" };
const limit = process.argv[2] === "10x" ? 327_680 : 32_768;
let checksum = 0;

for (let index = 0; index < limit; index++) {
  const item = { data: new ArrayBuffer(4096), label: "iteration " + index };
  checksum += item.data.byteLength + item.label.length;
}

console.log(anchor.text, checksum);
