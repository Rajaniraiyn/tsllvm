import {Buffer} from 'node:buffer';
import {appendFileSync, closeSync, existsSync, openSync, readFileSync, unlinkSync, writeSync} from 'node:fs';
import {appendFile} from 'node:fs/promises';
import process from 'node:process';

console.log(Buffer.from('a GVs!bG8=ignored', 'base64url').toString('hex'));
console.log(Buffer.from('fFe1xxab3', 'hex').toString('hex'), Buffer.from('***', 'base64').length);
console.log(Buffer.alloc(5, 'é', 'latin1').toString('hex'));

const path = './tsllvm-encoded-bytes-' + process.pid;
try {
  const fd = openSync(path, 'w');
  try { console.log(writeSync(fd, 'e9', null, 'hex')); }
  finally { closeSync(fd); }
  appendFileSync(path, '✓', 'utf8');
  await appendFile(path, 'ZG9uZQ', 'base64url');
  console.log(readFileSync(path, 'hex'));
  process.stdout.write('cHJvY2Vzcwo=', 'base64');
} finally {
  if (existsSync(path)) unlinkSync(path);
}
