// Save a CLI report without blocking the completion loop.
import {readFile, unlink, writeFile} from 'node:fs/promises';

const path = 'tsllvm-async-report-' + Date.now() + '-' + Math.random();
await writeFile(path, 'name,value\ncafé,5\n');
try {
  const contents = await readFile(path, 'utf8');
  const rows = contents.trim().split('\n');
  console.log(rows.length - 1, rows[1]);
} finally {
  await unlink(path);
}
