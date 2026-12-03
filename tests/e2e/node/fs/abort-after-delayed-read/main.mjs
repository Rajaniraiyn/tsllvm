// difftest: named-pipe
import { readFile } from 'node:fs/promises';
import { closeSync, openSync, writeSync } from 'node:fs';

const signal = { aborted: false, reason: 'cancel' };
const pending = readFile('./input', { signal });
const writer = openSync('./input', 'w');
setImmediate(() => {
  console.log('read pending');
  setImmediate(() => {
    signal.aborted = true;
    writeSync(writer, 'in flight');
    closeSync(writer);
    console.log('writer closed');
  });
});
try {
  await pending;
} catch (error) {
  console.log(error.name, error.code, error.cause);
}

const next = readFile('./input', 'utf8');
const nextWriter = openSync('./input', 'w');
writeSync(nextWriter, 'fresh');
closeSync(nextWriter);
console.log(await next);
