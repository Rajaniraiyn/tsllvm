const path = require('node:path');
let enumerations = 0;
const replacement = new Proxy({sep: 'replacement'}, {
  ownKeys() {
    enumerations++;
    return ['sep'];
  },
});
path.win32 = replacement;
const win32 = require('node:path/win32');
console.log(win32 === replacement, win32.sep);
path.win32 = {};
console.log(require('path/win32') === win32, enumerations);

let reads = 0;
const failure = {};
Object.defineProperty(path, 'posix', {
  get() {
    if (++reads === 1) {
      const partial = require('node:path/posix');
      console.log(partial !== path, Object.keys(partial).length);
      throw failure;
    }
    return 0;
  },
  configurable: true,
});

try {
  require('node:path/posix');
} catch (error) {
  console.log(error === failure);
}
try {
  require('path/posix');
} catch (error) {
  console.log(error.name, error.message);
}
Object.defineProperty(path, 'posix', {value: replacement});
try {
  require('node:path/posix');
} catch (error) {
  console.log(error.name, reads);
}
