let checksum = 0;
for (let i = 0; i < 100000; i++) {
  let word = "";
  for (let bit = 0; bit < 6; bit++) {
    word += ((i >>> bit) & 1) === 0 ? "é" : "b";
  }
  if (word < "ébébéb") checksum++;
}
console.log(checksum);
