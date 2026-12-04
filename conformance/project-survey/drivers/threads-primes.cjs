const { Worker, isMainThread, parentPort, workerData } = require("node:worker_threads");
const LIMIT = 4_000_000;
function countPrimes(from, to) {
  let count = 0;
  for (let n = Math.max(from, 2); n < to; n++) {
    let prime = n === 2 || n % 2 === 1;
    for (let d = 3; prime && d * d <= n; d += 2) if (n % d === 0) prime = false;
    if (prime) count++;
  }
  return count;
}
if (isMainThread) {
  const workers = Number(process.argv[2] ?? 1);
  // Interleaved blocks keep the per-worker cost even.
  const block = 10_000;
  let pending = workers;
  let total = 0;
  for (let w = 0; w < workers; w++) {
    const worker = new Worker(__filename, { workerData: { w, workers, block } });
    worker.on("message", (count) => {
      total += count;
      if (--pending === 0) console.log("primes below", LIMIT, total);
    });
    worker.on("error", (error) => {
      console.error(error);
      process.exitCode = 1;
    });
  }
} else {
  const { w, workers, block } = workerData;
  let count = 0;
  for (let start = w * block; start < LIMIT; start += workers * block) count += countPrimes(start, Math.min(LIMIT, start + block));
  parentPort.postMessage(count);
}
