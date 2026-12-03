// difftest: io-uring-fallback
import { unlink } from 'node:fs/promises';
import { existsSync, unlinkSync, writeFileSync } from 'node:fs';

const base = './tsllvm-fs-unlink-' + process.pid;
const paths = [];
try {
  for (let i = 0; i < 40; ++i) {
    const path = base + '-' + i;
    writeFileSync(path, 'data');
    paths.push(path);
  }

  const pending = paths.map((path) => unlink(path));
  queueMicrotask(() => console.log('submitted', pending.length));
  await Promise.all(pending);
  console.log('removed', paths.every((path) => !existsSync(path)));

  try {
    await unlink(paths[0]);
  } catch (error) {
    console.log(error.code, error.syscall, error.path === paths[0]);
  }
} finally {
  for (const path of paths) {
    if (existsSync(path)) unlinkSync(path);
  }
}
