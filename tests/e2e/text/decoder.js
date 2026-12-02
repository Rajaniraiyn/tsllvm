const make = TextDecoder;
const decoder = new make(" \tUTF8\n");
const bom = new Uint8Array([0xef, 0xbb, 0xbf, 65]);
console.log(decoder.encoding, decoder.fatal, decoder.ignoreBOM);
console.log(JSON.stringify(decoder.decode(bom.buffer)));
console.log(JSON.stringify(decoder.decode(new DataView(bom.buffer, 1, 2))));
console.log(JSON.stringify(new TextDecoder(undefined, { ignoreBOM: true }).decode(bom)));

const stream = { stream: true };
const head = new Uint8Array([0xef]);
console.log(JSON.stringify(decoder.decode(head, stream)));
head[0] = 65;
console.log(JSON.stringify(decoder.decode(new Uint8Array([0xbb]), stream)));
console.log(JSON.stringify(decoder.decode(new Uint8Array([0xbf, 0xf0, 0x9f]), stream)));
console.log(JSON.stringify(decoder.decode(undefined, stream)));
console.log(JSON.stringify(decoder.decode(new Uint8Array([0x98, 0x80]))));
console.log(JSON.stringify(decoder.decode(bom)));
console.log(JSON.stringify(decoder.decode(new Uint8Array([0xe0, 0x80, 0x80, 65]))));
console.log(JSON.stringify(decoder.decode(new Uint8Array([0xe2, 0x82]), stream)));
console.log(JSON.stringify(decoder.decode()));

const bomOnly = new Uint8Array([0xef, 0xbb, 0xbf]);
const incomplete = new Uint8Array([0xc4]);
const afterIncomplete = new TextDecoder();
console.log(JSON.stringify(afterIncomplete.decode(incomplete, stream)));
console.log(JSON.stringify(afterIncomplete.decode(bomOnly, stream)));
console.log(JSON.stringify(afterIncomplete.decode(bomOnly)));

const splitBom = new TextDecoder();
console.log(JSON.stringify(splitBom.decode(new Uint8Array([0xef]), stream)));
console.log(JSON.stringify(splitBom.decode(new Uint8Array([0xbb, 0xbf, 0xef, 0xbb, 0xbf]))));

const keepBom = new TextDecoder(undefined, { ignoreBOM: true });
console.log(JSON.stringify(keepBom.decode(incomplete, stream)));
console.log(JSON.stringify(keepBom.decode(bomOnly)));

const strict = new TextDecoder("utf-8", { fatal: true });
console.log(strict.fatal, JSON.stringify(strict.decode(new Uint8Array([0xe2]), stream)));
try {
  strict.decode(new Uint8Array([65]), stream);
} catch (error) {
  console.log(error instanceof TypeError, String(error.code), String(error.message));
}
console.log(JSON.stringify(strict.decode(bom, stream)));
console.log(JSON.stringify(strict.decode(bom)));

const buffer = new ArrayBuffer(8);
const view = new Uint8Array(buffer);
buffer.transfer();
console.log(JSON.stringify(decoder.decode(view)));

const original = TextDecoder.prototype.decode;
TextDecoder.prototype.decode = function () { return "replaced"; };
console.log(decoder.decode(bom), original.call(decoder, bom));
try {
  original.call({});
} catch (error) {
  console.log(error instanceof TypeError, String(error.code), String(error.message));
}
