import consoleDefault, { log as consoleLog } from 'node:console';
import * as ns from 'console';

console.log('global');
consoleLog('named', 1);
consoleDefault.log('default', 2);
ns.log('namespace', 3);

const saved = consoleDefault.log;
console.log(saved === consoleLog, saved === console.log, saved.length, saved.name);
saved('saved', 4);
