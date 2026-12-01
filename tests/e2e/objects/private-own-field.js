function total(iterations) {
  let sum = 0;
  for (let i = 0; i < iterations; i++) {
    const record = { amount: i * 0.25 };
    record.amount = record.amount * 2;
    sum += record.amount;
  }
  return sum;
}

function escaping(callback) {
  const record = { amount: 3 };
  callback(record);
  return record.amount;
}

Object.defineProperty(Object.prototype, "amount", {
  get() { throw new Error("inherited getter"); },
  configurable: true,
});
const sum = total(10);
const observed = escaping((record) => {
  Object.defineProperty(record, "amount", { get() { return "getter"; } });
});
delete Object.prototype.amount;
console.log(sum, observed);
