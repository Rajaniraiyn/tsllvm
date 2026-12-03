const samples = ["1.2345678901234567", "2.0000000000000004", "3.125e-24"];
let sum = 0;
for (let i = 0; i < 100000; ++i)
  sum += Number(samples[i % samples.length]);
console.log(sum.toFixed(9));
