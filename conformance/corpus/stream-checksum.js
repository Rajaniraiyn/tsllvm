// Adler-32 computed in two chunks, like a buffered checksum filter.
function checksum() {
  let a = 1;
  let b = 0;
  return function update(chunk) {
    for (let i = 0; i < chunk.length; i++) {
      a = (a + chunk.charCodeAt(i)) % 65521;
      b = (b + a) % 65521;
    }
    return ((b << 16) | a) >>> 0;
  };
}
const update = checksum();
console.log(update("Wiki"));
console.log(update("pedia"));
