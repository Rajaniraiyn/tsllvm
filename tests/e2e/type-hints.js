// The emoji takes four UTF-8 bytes and two UTF-16 code units.
// 😀
/** @param {number} left @param {number} right */
function 差(left, right) {
  return left - right;
}

/** @param {string} left @param {string} right */
function subtractStrings(left, right) {
  return left - right;
}

function twice(value) {
  return value - value - value;
}

console.log(差(5.5, 2), 差(-0, 0), 差(Infinity, Infinity), 差(NaN, 1));
// Deliberately violate the JSDoc contract, including one mismatch per side.
console.log(差("9.5", 2), 差(10, "2.5"), 差(true, null), 差(1), 差(差, 1));
console.log(subtractStrings("10", "2"), subtractStrings("x", "2"));
console.log(twice("3"), twice(2));
