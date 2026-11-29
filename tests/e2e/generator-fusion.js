function sum(limit, replace) {
  function* range(n) {
    for (let i = 0; i < n; i++) yield i;
  }
  if (replace) {
    range.prototype[Symbol.iterator] = function () {
      console.log("replacement");
      return [4, 5][Symbol.iterator]();
    };
  }
  let total = 0;
  for (const item of range(limit)) total += item;
  return total;
}
console.log(sum(10, false), sum(10, true), sum("10", false));
