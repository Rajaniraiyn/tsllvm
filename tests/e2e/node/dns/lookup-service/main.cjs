const { lookupService } = require('node:dns/promises');
const { access } = require('node:fs/promises');

for (const invoke of [
  () => lookupService('127.0.0.1'),
  () => lookupService(null, 80),
  () => lookupService('127.0.0.1\0', 80),
  () => lookupService('127.00.0.1', 80),
  () => lookupService('127.0.0.1', 65536),
  () => lookupService('::1', ' '),
]) {
  try {
    invoke();
  } catch (error) {
    console.log(error.name, error.code, error.message);
  }
}

const addresses = ['127.0.0.1', '::1', '::1%lo', '127.0.0.1'];
const lookups = addresses.map((address, index) =>
  lookupService(address, index < 3 ? '80' : 0)
);
Promise.all([access('.'), ...lookups]).then(([, ...results]) => {
  for (const { hostname, service } of results) console.log(hostname, service);
  process.nextTick(() => console.log('tick'));
  queueMicrotask(() => console.log('job'));
  setImmediate(() => console.log('immediate'));
});
queueMicrotask(() => console.log('submitted', lookups.length));
