function rounds(x) {
  const ceil = Math.ceil(x);
  const trunc = Math.trunc(x);
  const nearest = Math.round(x);
  console.log(Math.floor(x), ceil, trunc, nearest,
    Object.is(ceil, -0), Object.is(trunc, -0), Object.is(nearest, -0));
}

for (const x of [0, -0, -Number.MIN_VALUE, Number.MIN_VALUE, -0.5,
  0.49999999999999994, 0.5, -(2 ** 52) + 0.5, 2 ** 52 - 0.5,
  -(2 ** 53), 2 ** 53, NaN, -Infinity, Infinity]) {
  rounds(x);
}
