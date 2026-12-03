import util, {format, inspect, promisify, types} from 'node:util';
import bare from 'util';
import {syncBuiltinESMExports} from 'node:module';

console.log(util === bare, util.format === format, util.types === types);
console.log(format('x=%i y=%d %s %j %%', '4kg', {valueOf() { return 6; }}, 'text', {x: 1}));
const cyclic = {};
cyclic.self = cyclic;
console.log(format('%j', cyclic));
console.log(format('%s', Symbol('visible')), format('%d', Symbol()));
console.log(inspect({content: [1, 'x', true]}));
console.log(inspect(cyclic));
console.log(inspect({a: {b: 1}}, {depth: 0}));
console.log(inspect({[inspect.custom](depth) { return 'custom:' + depth; }}));
console.log(inspect.custom === Symbol.for('nodejs.util.inspect.custom'));
console.log(types.isArrayBuffer(new ArrayBuffer(2)), types.isArrayBuffer(new SharedArrayBuffer(2)));
console.log(types.isSharedArrayBuffer(new SharedArrayBuffer(2)), types.isDataView(new DataView(new ArrayBuffer(4))));
console.log(types.isUint8Array(Buffer.from([1])), types.isTypedArray(Object.create(Uint8Array.prototype)));
console.log(types.isMap(new Map()), types.isMapIterator(new Map().keys()), types.isSetIterator(new Set().keys()));
console.log(types.isDate(new Date(0)), types.isRegExp(/test/), types.isProxy(new Proxy({}, {})));
console.log(types.isNativeError(new TypeError('x')), types.isNumberObject(Object(4)));

function increment(value, callback) { callback(null, this.offset + value); }
const promiseIncrement = promisify(increment);
console.log(promiseIncrement.name, promiseIncrement.length, promisify(promiseIncrement) === promiseIncrement);
const receiver = {offset: 5};
promiseIncrement.call(receiver, 4).then(value => {
  console.log('result', value);
  return promisify(callback => {callback('failure'); callback(null, 'ignored');})();
}).catch(error => console.log('caught', error));
function custom() {}
custom[promisify.custom] = () => 7;
console.log(promisify(custom) === custom[promisify.custom], promisify(custom)());
try { promisify({}); }
catch (error) { console.log(error.code, error.message); }

const original = format;
util.format = () => 'replacement';
console.log(format === original);
syncBuiltinESMExports();
console.log(format());
util.format = original;
syncBuiltinESMExports();
