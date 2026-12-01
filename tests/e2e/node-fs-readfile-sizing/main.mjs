import { closeSync, existsSync, openSync, readFileSync, readSync, unlinkSync, writeFileSync } from 'node:fs';

const path = './tsllvm-readfile-sizing-' + process.pid;
const text = 'x'.repeat(65535) + '🙂' + 'héllo'.repeat(140000);
try {
  writeFileSync(path, text);
  const whole = readFileSync(path, 'utf8');
  console.log(whole.length, whole === text);

  const fd = openSync(path, 'r');
  try {
    console.log(readSync(fd, new Uint8Array(19), 0, 19));
    const tail = readFileSync(fd, 'utf-8');
    console.log(tail.length, tail === text.slice(19));
    console.log(readFileSync(fd, 'utf8').length);
  } finally {
    closeSync(fd);
  }
} finally {
  if (existsSync(path)) unlinkSync(path);
}
