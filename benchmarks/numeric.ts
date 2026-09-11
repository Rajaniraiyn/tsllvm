function work(limit: number): number {
  let total = 0;
  for (let i = 0; i < limit; i++) {
    total += (i * 17 + 3) % 97;
  }
  return total;
}

if (work(10000000) !== 479999925) {
  process.exit(1);
}
