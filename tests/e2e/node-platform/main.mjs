import { closeSync, fstatSync, lstatSync, openSync, statSync, unlinkSync } from 'node:fs';
import { freemem, networkInterfaces, totalmem } from 'node:os';

const sharedPath = process.argv[2];
const path = sharedPath ?? './tsllvm-platform-' + Date.now() + '-' + Math.random();
const before = BigInt(Date.now() - 1000) * 1000000n;
const fd = openSync(path, sharedPath === undefined ? 'wx' : 'r');
try {
  const stat = statSync(path, { bigint: true });
  const lstat = lstatSync(path, { bigint: true });
  const fstat = fstatSync(fd, { bigint: true });
  for (const key of ['atimeNs', 'mtimeNs', 'ctimeNs', 'birthtimeNs']) {
    console.log(stat[key] === lstat[key], stat[key] === fstat[key]);
    if (sharedPath === undefined) console.log(stat[key] >= before);
    else console.log(stat[key]);
  }
} finally {
  closeSync(fd);
  if (sharedPath === undefined) unlinkSync(path);
}

const total = totalmem();
const free = freemem();
console.log(total > 0, free >= 0 && free <= total);
const interfaces = networkInterfaces();
const loopback = Object.values(interfaces).flat().find(entry => entry.address === '127.0.0.1');
console.log(loopback?.family, loopback?.internal, loopback?.mac);
if (sharedPath !== undefined) console.log(total, JSON.stringify(interfaces));
