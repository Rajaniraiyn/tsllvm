// difftest: compare-merged-output
// stdout and stderr share one pipe here. Writing to process.stdout makes that
// pipe nonblocking, and console.error must still deliver every line while the
// pipe is full.
import process from 'node:process';

process.stdout.write('start\n');
const filler = 'e'.repeat(1000);
for (let i = 0; i < 512; i++) console.error(i + ' ' + filler);
console.log('done');
