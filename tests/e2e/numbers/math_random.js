// difftest: random-seed 42
let i = 0;
while (i < 130) {
  const value = Math.random();
  if (i < 3 || i >= 62 && i <= 66 || i >= 126) console.log(value.toFixed(17));
  if (value < 0 || value >= 1) console.log("outside [0, 1)");
  i++;
}
const saved = Math.random;
Math.random = () => 0.5;
console.log(Math.random(), saved().toFixed(17));
