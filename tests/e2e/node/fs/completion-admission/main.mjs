import { access } from 'node:fs/promises';
import { existsSync, unlinkSync, writeFileSync } from 'node:fs';

const path = './tsllvm-fs-completion-' + process.pid;
writeFileSync(path, 'ready');

try {
  const pending = Array.from({ length: 16 }, () => access(path));
  console.log('submitted');
  queueMicrotask(() => console.log('queued before completion'));
  await Promise.all(pending);
  console.log('completed', pending.length);

  process.nextTick(() => console.log('completion tick'));
  queueMicrotask(() => console.log('completion microtask'));
  await new Promise((resolve) => {
    setTimeout(() => {
      console.log('completion timer');
      resolve();
    }, 1);
    setImmediate(() => console.log('completion immediate'));
  });
} finally {
  if (existsSync(path)) unlinkSync(path);
}
