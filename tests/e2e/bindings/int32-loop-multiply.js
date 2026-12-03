function overflow() {
  let product = 1073741824;
  for (let i = 0; i < 2; i++) product *= 2;
  return product;
}

function signedZero() {
  let product = 0;
  for (let i = 0; i < 3; i++) product *= -1;
  return product;
}

function notANumber() {
  let product = 0;
  for (let i = 0; i < 2; i++) product *= Infinity;
  return product;
}

let order = "";
const left = { valueOf() { order += "L"; return 3; } };
const right = { valueOf() { order += "R"; return 5; } };
let product = left;
for (let i = 0; i < 2; i++) product *= right;

console.log(overflow(), 1 / signedZero(), notANumber(), product, order);
