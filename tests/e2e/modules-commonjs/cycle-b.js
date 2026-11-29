console.log('begin b');
const a = require('./cycle-a');
exports.seen = a.start;
console.log('end b', exports.seen);
