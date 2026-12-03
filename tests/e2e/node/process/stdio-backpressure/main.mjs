// difftest: compare-stderr
// difftest: stdout-gate
import process from 'node:process';
import { Buffer } from 'node:buffer';

const { stdout, stderr } = process;
const chunk = Buffer.alloc(1024 * 1024, 97);
stdout.once('drain', () => {
  stderr.write('drain ' + stdout.writableLength + ' ' + stdout.writableNeedDrain + '\n');
  process.nextTick(() => stderr.write('drain tick\n'));
});
const first = stdout.write(chunk, error => stderr.write('first callback ' + error + '\n'));
const second = stdout.write('suffix\n', error => stderr.write('second callback ' + error + '\n'));
console.log('console suffix');
stderr.write('queued ' + first + ' ' + second + ' ' + stdout.writableNeedDrain + '\n');
setImmediate(() => stderr.write('difftest: release stdout\n'));
process.on('beforeExit', () => stderr.write('beforeExit\n'));
process.on('exit', () => stdout.write('exit\n'));
