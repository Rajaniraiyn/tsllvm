console.log('start', typeof __filename, __dirname);
require('./cycle-a');
require('./cycle-a');
console.log(require('./' + `dir`));
console.log(require('./esm.mjs').answer);
console.log(require('./interop.mjs'));
console.log(require('./condition.cjs'));
require('node:console').log('built-in');
try {
  require('./retry.cjs');
} catch (e) {
  console.log('caught', e);
}
try {
  require('./retry.cjs');
} catch (e) {
  console.log('caught again', e);
}
const namespace = require('./esm.mjs');
console.log(namespace === require('./esm.mjs'), namespace.answer, namespace.__esModule);
const marker = Object.getOwnPropertyDescriptor(namespace, '__esModule');
console.log(marker.value, marker.writable, marker.enumerable, marker.configurable);
console.log(require('./punctuation#name.cjs'));
