import * as nodeModule from 'node:module';
import { syncBuiltinESMExports } from 'node:module';
import nodeProcess, { nextTick } from 'node:process';
import timers, { setImmediate as schedule, clearImmediate as cancel } from 'node:timers';
import required from './require.cjs';

const original = schedule;
const originalTick = nextTick;
console.log(timers === required.timers, nodeProcess === required.process);
console.log(original === setImmediate, originalTick === process.nextTick);
console.log(timers.clearTimeout !== timers.clearInterval, required.sync === syncBuiltinESMExports);

globalThis.setImmediate = () => undefined;
required.timers.setImmediate = (callback) => {
  console.log('wrapped immediate');
  return original(callback);
};
required.process.nextTick = (callback) => {
  console.log('wrapped tick');
  return originalTick(callback);
};
console.log(schedule === original, nextTick === originalTick, timers.setImmediate !== setImmediate);
nodeModule.syncBuiltinESMExports();
console.log(schedule === timers.setImmediate, nextTick === nodeProcess.nextTick);
cancel(schedule(() => console.log('cancelled')));
nextTick(() => console.log('tick'));
schedule(() => console.log('immediate'));
required.process.nextTick = originalTick;
required.timers.setImmediate = original;
globalThis.setImmediate = original;
required.sync();
