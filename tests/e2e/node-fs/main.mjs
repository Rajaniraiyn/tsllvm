import fs, {
  accessSync, appendFileSync, closeSync, existsSync, fsyncSync, openSync,
  readFileSync, renameSync, unlinkSync, writeFileSync,
} from 'node:fs';
import bare from 'fs';
import { syncBuiltinESMExports } from 'node:module';

const previous = existsSync;
console.log(fs === bare, previous === fs.existsSync);
fs.existsSync = () => 'replaceable';
console.log(previous === existsSync);
syncBuiltinESMExports();
console.log(existsSync());
fs.existsSync = previous;
syncBuiltinESMExports();

const path = 'tsllvm-fs-fixture-' + Date.now() + '-' + Math.random();
const renamed = path + '-renamed';
try {
  console.log(existsSync(path));
  writeFileSync(path, 'cafc', 'hex');
  appendFileSync(Buffer.from(path), new Uint8Array([32, 49, 50]));
  console.log(existsSync(path), accessSync(path, 4));
  console.log(readFileSync(path).toString('hex'));
  console.log(readFileSync(path, 'base64url'));

  const fd = openSync(path, 'a+');
  try {
    writeFileSync(fd, ' ok', { encoding: 'utf8', flush: true });
    fsyncSync(fd);
  } finally {
    closeSync(fd);
  }
  renameSync(path, renamed);
  console.log(existsSync(path), existsSync(renamed));
  console.log(readFileSync(renamed, 'utf8'));

  const target = new Uint8Array(16);
  const stored = readFileSync(renamed, { buffer(size) {
    console.log('size', size);
    return target.subarray(2);
  } });
  console.log(stored instanceof Buffer, stored.buffer === target.buffer, stored.byteOffset);
  console.log(stored.toString('hex'), target[1], target[2]);
} finally {
  if (existsSync(path)) unlinkSync(path);
  if (existsSync(renamed)) unlinkSync(renamed);
}

const missing = './tsllvm-missing-file-for-errno-check';
for (const run of [
  () => readFileSync(missing),
  () => writeFileSync(missing + '/no-parent', 'text'),
  () => accessSync(missing),
  () => renameSync(missing, './tsllvm-missing-target-for-errno-check'),
  () => unlinkSync(missing),
  () => readFileSync('.'),
  () => closeSync(123456),
  () => openSync(missing, 'bad'),
  () => readFileSync('bad\0path'),
  () => writeFileSync(missing, 5),
  () => readFileSync(missing, { encoding: 'bad' }),
]) {
  try { run(); }
  catch (error) {
    console.log(error.name, error.code, error.errno, error.syscall, error.path, error.dest);
    console.log(error.message);
  }
}
