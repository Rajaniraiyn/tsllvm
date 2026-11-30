function counted() {
  let total = 2117483646;
  for (let i = 0; i < 30000003; i++) total += 1;
  return total;
}
console.log(counted());
