console.log(((a, b, enabled, word) => {
  return enabled && word === "λ" ? a + b : a - b;
})(41, 0.25, true, "λ"));

function forward(value) {
  return ((first, flag) => flag ? first : false)(value, true);
}
console.log(forward("string"), forward(-0), forward(2n));
console.log(((a, b) => Object.is(a + b, -0))(-0, -0));

const read = (initial => {
  let value = initial;
  if (false) value = "unreachable";
  return update => {
    if (update) value = (number => number)(29);
    return value - 1;
  };
})(12);
console.log(read(false), read(true), read(false));

for (const value of ["2.5", Symbol("cannot coerce")]) {
  try {
    console.log(+value);
  } catch (error) {
    console.log(error.name);
  }
}
