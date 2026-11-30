function positive() {
  let sum = 2147483646;
  for (let i = 0; i < 5; i++) sum += i;
  return sum;
}

function negative() {
  let sum = -2147483647;
  for (let i = 0; i < 5; i++) sum -= i;
  return sum;
}

function intermediate() {
  let value = 2147483647;
  let sum = 0;
  for (let i = 0; i < 4; i++) {
    value = value + 2;
    sum += value;
    value = value - 2;
  }
  return [value, sum];
}

function signedZero() {
  let value = -0;
  for (let i = 0; i < 3; i++) value -= 0;
  return 1 / value;
}

console.log(positive(), negative(), intermediate(), signedZero());
