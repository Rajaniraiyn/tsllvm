const bytes = Uint8Array.fromHex("0061Ff");
console.log(bytes.toHex(), bytes.toBase64(), bytes.toBase64({ alphabet: "base64url" }));
console.log(Uint8Array.fromBase64(" Y W J j \n ZA == ").toHex());
console.log(new Uint8Array([255, 239]).toBase64({ alphabet: "base64url", omitPadding: true }));
console.log(Uint8Array.fromBase64("_-8", { alphabet: "base64url" }).join());
const target = new Uint8Array(4);
const hex = target.setFromHex("FF00010299");
console.log(hex.read, hex.written, target.toHex());
const partial = target.setFromBase64("YWJjZA", { lastChunkHandling: "stop-before-partial" });
console.log(partial.read, partial.written, target.toHex());
const small = new Uint8Array(1);
const padded = small.setFromBase64(" YQ== ");
console.log(padded.read, padded.written, small[0]);
try {
  target.setFromBase64("eHl6!", { lastChunkHandling: "strict" });
} catch (error) {
  console.log(error.name, error.message, target.toHex());
}
try {
  Uint8Array.fromBase64("YR==", { lastChunkHandling: "strict" });
} catch (error) {
  console.log(error.name, error.message);
}
try {
  target.setFromHex("124Z");
} catch (error) {
  console.log(error.name, error.message, target.toHex());
}
try {
  target.setFromHex("abＦ0");
} catch (error) {
  console.log(error.name, error.message, target.toHex());
}

const exact = new Uint8Array(3);
const paddedRead = exact.setFromBase64("YWJj ");
console.log(paddedRead.read, paddedRead.written, exact.toHex());
try {
  exact.setFromBase64("eHl6!");
} catch (error) {
  console.log(error.name, error.message, exact.toHex());
}
try {
  Uint8Array.fromBase64("YQ=", { lastChunkHandling: "strict" });
} catch (error) {
  console.log(error.name, error.message);
}
