console.log(((a, b, enabled, word) => {
  return enabled && word === "λ" ? a + b : a - b;
})(41, 0.25, true, "λ"));

function forward(value) {
  return ((first, flag) => flag ? first : false)(value, true);
}
console.log(forward("string"), forward(-0), forward(2n));
console.log(((a, b) => Object.is(a + b, -0))(-0, -0));
