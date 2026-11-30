const namespace = require('./default.mjs');
const marker = Object.getOwnPropertyDescriptor(namespace, '__esModule');
console.log(marker.value, marker.writable, marker.enumerable, marker.configurable);
