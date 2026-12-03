// difftest: io-uring-fallback
import { existsSync, unlinkSync, writeFileSync } from 'node:fs';
import { unlink } from 'node:fs/promises';
import { hrtime } from 'node:process';

const measured = process.env.TSLLVM_BENCH_UNLINK === '1';
const bursts = measured ? 10 : 3;
const width = 40;
const paths = Array.from({ length: width }, (_, i) =>
  './tsllvm-unlink-batch-' + process.pid + '-' + i
);
const latencies = [];
let removed = 0;
try {
  for (let burst = 0; burst < bursts; ++burst) {
    for (const path of paths) writeFileSync(path, 'data');
    const pending = paths.map((path) => {
      if (!measured) return unlink(path);
      const start = hrtime.bigint();
      return unlink(path).then(() => {
        latencies.push(Number(hrtime.bigint() - start));
      });
    });
    await Promise.all(pending);
    for (const path of paths) {
      if (existsSync(path)) throw new Error('unlink did not remove ' + path);
      ++removed;
    }
  }
} finally {
  for (const path of paths) {
    if (existsSync(path)) unlinkSync(path);
  }
}
console.log('removed', removed);
if (measured) console.log('latency ns', latencies.join(','));
