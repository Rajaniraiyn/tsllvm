import promiseFs, {access, rename, unlink} from 'node:fs/promises';
import bare from 'fs/promises';
import {existsSync, writeFileSync, unlinkSync} from 'node:fs';
import {syncBuiltinESMExports} from 'node:module';

console.log(promiseFs === bare, promiseFs.access === access);
const original = access;
promiseFs.access = () => 'patched';
console.log(access === original);
syncBuiltinESMExports();
console.log(access());
promiseFs.access = original;
syncBuiltinESMExports();

const path = './tsllvm-fs-promises-' + Date.now() + '-' + Math.random();
const dest = path + '-renamed';
try {
  writeFileSync(path, 'example');
  const pending = access(path);
  console.log(pending instanceof Promise);
  queueMicrotask(() => console.log('initial microtask'));
  await pending;
  console.log('accessible');
  await rename(path, dest);
  console.log(existsSync(path), existsSync(dest));
  await unlink(dest);
  console.log(existsSync(dest));
} finally {
  if (existsSync(path)) unlinkSync(path);
  if (existsSync(dest)) unlinkSync(dest);
}
try {
  await access('./tsllvm-fs-promises-missing-fixture');
} catch (error) {
  console.log(error.code, error.errno, error.syscall, error.path, error.message);
}
try {
  const rejection = unlink(123);
  console.log(rejection instanceof Promise);
  await rejection;
} catch (error) {
  console.log(error.code, error.message);
}
