function sum() {
  let total = 2147483646;
  let negativeZero = -0;
  let nan = 0;
  let odd = false;
  for (let i = 0; i < 5; i++) {
    total += i;
    negativeZero *= 2;
    nan = nan / 0;
    odd = i < 2 ? true : odd && i < 3;
  }
  console.log(total, 1 / negativeZero, nan, nan >= 0, nan !== nan, odd);
}
sum();

function rounded() {
  let total = 9007199254740990;
  for (let i = 0; i < 5; i++) total++;
  return total;
}
console.log(rounded());

function reassign() {
  let value = 2147483647;
  const bump = () => value++;
  for (let i = 0; i < 3; i++) console.log(bump(), value);
}
reassign();
