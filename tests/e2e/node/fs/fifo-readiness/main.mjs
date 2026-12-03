// difftest: named-pipe
import { readFile } from 'node:fs/promises';
import { closeSync, openSync, writeSync } from 'node:fs';

function readPipe(label) {
  const pending = readFile('./input', 'utf8');
  const fd = openSync('./input', 'w');
  setImmediate(() => {
    console.log(label, 'first chunk');
    writeSync(fd, 'hello ');
    setImmediate(() => {
      console.log(label, 'close');
      writeSync(fd, 'world');
      closeSync(fd);
    });
  });
  return pending;
}

console.log('first', await readPipe('first'));

const signal = { aborted: false, reason: 'stop' };
const aborted = readFile('./input', { signal });
const fd = openSync('./input', 'w');
signal.aborted = true;
closeSync(fd);
try {
  await aborted;
} catch (error) {
  console.log(error.name, error.code, error.cause);
}

console.log('second', await readPipe('second'));
