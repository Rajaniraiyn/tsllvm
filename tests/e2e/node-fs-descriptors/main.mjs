import { closeSync, openSync, readFileSync, readSync, unlinkSync, writeSync } from 'node:fs';

const path = './tsllvm-fs-descriptors-' + Date.now() + '-' + Math.random();
const fd = openSync(path, 'wx+');
try {
  console.log(writeSync(fd, '48656c6c6f', null, 'hex'));
  const backing = new ArrayBuffer(8);
  const bytes = new Uint8Array(backing);
  const words = new Uint16Array(backing, 2, 3);
  bytes[3] = 33;
  bytes[4] = 63;
  console.log(writeSync(fd, words, { offset: 1, length: 2, position: 1 }));
  console.log(readFileSync(path, 'utf8'));
  console.log(writeSync(fd, 'é', null, 'latin1'));
  const result = new Uint8Array(8);
  console.log(readSync(fd, result, 0, 3, 1n), [...result].join(','));
  const destination = new DataView(backing, 1, 5);
  console.log(readSync(fd, destination, {
    get offset() { console.log('offset'); return 2; },
    get length() { console.log('length'); return 1; },
    get position() { console.log('position'); return 0; },
  }), [...bytes].join(','));
  console.log(readSync(-1, result, 0, 0, null));
  for (const run of [
    () => readSync(fd, result, 0, 1, '0'),
    () => readSync(fd, result, 0, 1, 9223372036854775807n),
    () => readSync(fd, Buffer.alloc(0), 0, 1),
    () => writeSync(fd, result, 9, 0),
    () => writeSync(fd, result, 2, 9),
    () => writeSync(fd, '0', 0, 'hex'),
  ]) {
    try { run(); }
    catch (error) { console.log(error.code, error.message); }
  }
} finally {
  closeSync(fd);
  unlinkSync(path);
}
try {
  readSync(fd, Buffer.alloc(1));
} catch (error) {
  console.log(error.code, error.errno, error.syscall, error.path, error.message);
}
