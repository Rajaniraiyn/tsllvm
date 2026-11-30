const initial = require('./dep.cjs');
const path = require.resolve('./dep.cjs');

setImmediate(() => {
    const record = require.cache[path];
    console.log(record.exports === initial, record.parent === module, require('./dep.cjs').value);
});
