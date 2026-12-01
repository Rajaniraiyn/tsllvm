console.log(((value) => value)(10));
console.log(Object.is(((value) => value)(-0), -0));
console.log(((value) => value)(true), ((value) => value)("native"));

function run(fail) {
  return ((shouldThrow) => {
    if (shouldThrow) throw 13;
    return 20;
  })(fail);
}

console.log(run(false));
try {
  run(true);
} catch (error) {
  console.log(error);
}
