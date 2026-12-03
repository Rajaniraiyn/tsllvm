let checksum = 0;
for (let i = 0; i < 100_000; ++i) {
  try {
    if (i & 1) throw new Error("odd");
    throw new TypeError("even");
  } catch (error) {
    checksum += error.message.length;
  }
}
console.log(checksum);
