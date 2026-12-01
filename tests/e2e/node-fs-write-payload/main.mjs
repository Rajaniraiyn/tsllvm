import {appendFileSync, existsSync, readFileSync, unlinkSync, writeFileSync} from 'node:fs';
import {appendFile, writeFile} from 'node:fs/promises';

const syncPath = './tsllvm-fs-write-' + process.pid + '-sync';
const promisePath = './tsllvm-fs-write-' + process.pid + '-promise';
try {
  const bytes = new Uint8Array([17, 34, 51, 68]);
  const view = new DataView(bytes.buffer, 1, 2);
  writeFileSync(syncPath, 'éß', 'latin1');
  await writeFile(promisePath, 'éß', 'latin1');
  appendFileSync(syncPath, 'aGk', 'base64url');
  await appendFile(promisePath, 'aGk', 'base64url');
  appendFileSync(syncPath, view);
  await appendFile(promisePath, view);
  console.log(readFileSync(syncPath, 'hex'), readFileSync(promisePath, 'hex'));

  try { writeFileSync(syncPath, false); }
  catch (error) { console.log(error.code, error.message); }
  try { await writeFile(promisePath, false); }
  catch (error) { console.log(error.code, error.message); }
} finally {
  if (existsSync(syncPath)) unlinkSync(syncPath);
  if (existsSync(promisePath)) unlinkSync(promisePath);
}
