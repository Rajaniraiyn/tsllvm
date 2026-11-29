function sum(limit) {
  function* range(n) {
    for (let i = 0; i < n; i++) yield i;
  }
  const iterator = range(limit);
  let total = 0;
  for (const item of iterator) total += item;
  return total;
}
console.log(sum(250000));
