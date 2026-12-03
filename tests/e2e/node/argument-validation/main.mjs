import {Buffer} from 'node:buffer';
import {closeSync, mkdirSync, renameSync} from 'node:fs';
import {getPriority} from 'node:os';
import {relative} from 'node:path';

const checks = [
  () => Buffer.alloc(4).readUInt8('0'),
  () => Buffer.concat([null]),
  () => closeSync(2.5),
  () => mkdirSync('tsllvm-invalid-recursive', {recursive: 'yes'}),
  () => renameSync('tsllvm-missing-source', 4),
  () => getPriority('1'),
  () => getPriority(2147483648),
  () => relative(false, 'file'),
];

for (const check of checks) {
  try { check(); }
  catch (error) { console.log(error.name, error.code, error.message); }
}
