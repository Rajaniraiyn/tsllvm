import consoleDefault, { log as consoleLog } from 'node:console';
import * as ns from 'console';

console.log('global');
consoleLog('named', 1);
consoleDefault.log('default', 2);
ns.log('namespace', 3);
