import {accessSync, existsSync, renameSync, unlinkSync, writeFileSync} from 'node:fs';
import {access, rename, unlink} from 'node:fs/promises';

const source = './tsllvm-fs-operation-' + process.pid;
const target = source + '-target';
try {
  writeFileSync(source, 'payload');
  console.log(accessSync(source), await access(source));
  console.log(renameSync(source, target), await rename(target, source));
  console.log(existsSync(source), existsSync(target));
  console.log(unlinkSync(source));
  writeFileSync(source, 'payload');
  console.log(await unlink(source), existsSync(source));
} finally {
  if (existsSync(source)) unlinkSync(source);
  if (existsSync(target)) unlinkSync(target);
}

const missing = './tsllvm-fs-operation-missing';
const missingTarget = missing + '-target';
const sync = [() => accessSync(missing), () => unlinkSync(missing),
  () => renameSync(missing, missingTarget), () => renameSync(missing, 1)];
const promises = [() => access(missing), () => unlink(missing),
  () => rename(missing, missingTarget), () => rename(missing, 1)];
for (let i = 0; i < sync.length; i++) {
  try { sync[i](); }
  catch (error) {
    console.log(error.code, error.errno, error.syscall, error.path, error.dest, error.message);
  }
  try { await promises[i](); }
  catch (error) {
    console.log(error.code, error.errno, error.syscall, error.path, error.dest, error.message);
  }
}
