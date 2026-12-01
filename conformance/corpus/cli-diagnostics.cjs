// Format a small report with nested data using ordinary Node utility imports.
const {format, inspect, types} = require('node:util');

const report = {source: 'config.json', count: 3};
console.log(format('%s has %d entries', report.source, report.count));
console.log(inspect({binary: types.isTypedArray(new Uint8Array(2)), items: [1, 2, 3]}));
