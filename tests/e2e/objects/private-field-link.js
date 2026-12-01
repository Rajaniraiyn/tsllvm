"use strict";

function total(iterations) {
  let sum = 0;
  for (let i = 0; i < iterations; i++) {
    const record = { amount: i * 0.25 };
    record.amount = record.amount * 2;
    sum += record.amount;
  }
  return sum;
}

const result = { amount: total(1000), unit: "points" };
console.log(result.amount, result.unit);
