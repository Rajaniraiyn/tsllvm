const values = [9, 10, 999999, 1000000, -4294967295, 4294967295, 4294967296, 4294967294.5];
for (const value of values) console.log(String(value));

const sparse = [1];
sparse[999999] = 2;
Object.defineProperty(Array.prototype, "999990", {
  get() { return 3; },
  configurable: true,
});
try {
  const visits = [];
  const found = sparse.some((value, index) => {
    visits.push(index + "=" + value);
    return false;
  });
  console.log(found, visits.join(","));
  console.log(sparse.filter(value => value > 1).join(","));
} finally {
  delete Array.prototype[999990];
}
