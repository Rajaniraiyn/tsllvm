// Reduce fixed ratios as a batch, including sign normalization.
function gcd(a, b) {
  while (b !== 0) {
    const r = a % b;
    a = b;
    b = r;
  }
  return a;
}

function ratio(numerator, denominator) {
  if (denominator < 0) {
    numerator = -numerator;
    denominator = -denominator;
  }
  const divisor = gcd(numerator < 0 ? -numerator : numerator, denominator);
  return numerator / divisor + "/" + denominator / divisor;
}

console.log(ratio(1920, 1080));
console.log(ratio(44100, -48000));
console.log(ratio(0, 360));
