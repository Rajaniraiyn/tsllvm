import consoleDefault, { log as consoleLog } from 'node:console';
import * as ns from 'console';

console.log('global');
consoleLog('named', 1);
consoleDefault.log('default', 2);
ns.log('namespace', 3);

const saved = consoleDefault.log;
console.log(saved === consoleLog, saved === console.log, saved.length, saved.name);
saved('saved', 4);

import required from './required.cjs';
console.log('same console', consoleDefault === required, ns.default === required);
required.log = text => saved('wrapped', text);
console.log('global wrapper');
consoleDefault.log('default wrapper');
consoleLog('named original');
ns.log('namespace original');
required.log = saved;

globalThis.console = { log: text => saved('replaced global', text) };
console.log('independent');
consoleDefault.log('module unchanged');
globalThis.console = required;
