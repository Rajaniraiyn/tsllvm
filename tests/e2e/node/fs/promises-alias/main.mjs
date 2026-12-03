import fs, {promises} from 'node:fs';
import {syncBuiltinESMExports} from 'node:module';

const descriptor = Object.getOwnPropertyDescriptor(fs, 'promises');
console.log(promises === fs.promises, descriptor.get.name, descriptor.set,
            descriptor.enumerable, descriptor.configurable);

const original = promises;
const replacement = {};
Object.defineProperty(fs, 'promises', {value: replacement, configurable: true});
console.log(promises === original);
syncBuiltinESMExports();
console.log(promises === replacement);
Object.defineProperty(fs, 'promises', descriptor);
syncBuiltinESMExports();
console.log(promises === original);

promises.access('.').then(() => console.log('access complete'));
promises.readFile(null).catch(error => console.log(error.code));
console.log('end of entry');
