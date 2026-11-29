console.log('begin a', this === exports);
exports.start = 'partial a';
const b = require('./cycle-b');
console.log('end a', b.seen);
