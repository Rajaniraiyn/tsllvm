const namespace = require('./default.mjs');
const marker = Object.getOwnPropertyDescriptor(namespace, '__esModule');
console.log(marker.value, marker.writable, marker.enumerable, marker.configurable);
const keys = Reflect.ownKeys(namespace);
console.log(keys.length, keys[0], keys[1], keys[2] === Symbol.toStringTag,
            namespace[Symbol.toStringTag]);
