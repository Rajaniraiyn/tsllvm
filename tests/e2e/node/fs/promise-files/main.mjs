import {appendFile, readFile, unlink, writeFile} from 'node:fs/promises';
import {existsSync, unlinkSync} from 'node:fs';

const path = './tsllvm-promise-files-' + Date.now() + '-' + Math.random();
try {
  const pending = writeFile(path, 'cafc', 'hex');
  console.log(pending instanceof Promise);
  queueMicrotask(() => console.log('before write completion'));
  await pending;
  await appendFile(path, new Uint8Array([32, 44, 50]));
  const bytes = await readFile(path);
  console.log(bytes instanceof Buffer, bytes.toString('hex'), bytes.buffer.byteLength);
  console.log(await readFile(path, 'base64'));
  const storage = new Uint8Array(12);
  const target = await readFile(path, {buffer(size) {
    console.log('size', size);
    return storage.subarray(3);
  }});
  console.log(target.buffer === storage.buffer, target.byteOffset, target.toString('hex'));
  const reads = [readFile(path, 'hex'), readFile(path, 'base64'),
    readFile(path, 'hex'), readFile(path, 'base64'), readFile(path, 'hex')];
  console.log('concurrent reads', (await Promise.all(reads)).join(' '));
  await writeFile(path, '', {flush: true});
  const empty = await readFile(path);
  console.log(empty.length, empty.buffer.byteLength);
  await unlink(path);
} finally {
  if (existsSync(path)) unlinkSync(path);
}

try {
  await readFile('./tsllvm-promise-files-missing-fixture');
} catch (error) {
  console.log(error.code, error.errno, error.syscall, error.path);
}
