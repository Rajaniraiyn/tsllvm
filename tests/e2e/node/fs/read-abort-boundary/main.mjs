import { readFile } from 'node:fs/promises';
import { unlinkSync, writeFileSync } from 'node:fs';

const path = './tsllvm-read-abort-boundary-' + process.pid;
const trace = [];
let aborted = false;
const signal = {
  get aborted() {
    if (aborted) trace.push('abort observed');
    return aborted;
  },
  reason: 'stop before reading',
};

writeFileSync(path, 'contents');
try {
  let resolveImmediate;
  const immediate = new Promise((resolve) => {
    resolveImmediate = resolve;
  });
  try {
    await readFile(path, {
      signal,
      buffer(size) {
        trace.push('buffer callback');
        aborted = true;
        setImmediate(() => {
          trace.push('immediate');
          resolveImmediate();
        });
        return new Uint8Array(size);
      },
    });
  } catch (error) {
    console.log(error.name, error.code, error.cause);
  }
  await immediate;
  console.log(trace.join(', '));
  console.log(await readFile(path, 'utf8'));
} finally {
  unlinkSync(path);
}
