import shared, { log } from 'node:console';
import { report } from './report.mjs';

const original = shared.log;
report('original');
shared.log = (value) => log('patched', value);
report('cross-module');
console.log(restore());
report('restored');
console.log(shared.log === original, log === original);

function restore() {
  console.log = original;
  return 'old callee';
}
