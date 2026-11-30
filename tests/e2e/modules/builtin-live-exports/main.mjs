import shared, { log, info, warn } from 'node:console';
import * as namespace from 'console';
import { syncBuiltinESMExports } from 'node:module';
import required from './require.cjs';
import { relay } from './relay.mjs';

const original = log;
const originalInfo = info;
const originalWarn = warn;
const replacement = (value) => original('wrapped:', value);
required.log = replacement;
original(shared === required, log === original, namespace.log === original, relay === original);
original(syncBuiltinESMExports());
original(log === replacement, namespace.log === replacement, relay === replacement);
relay('through a re-export');
required.extra = 1;
delete required.info;
Object.setPrototypeOf(required, { info: originalInfo });
Object.defineProperty(required, 'warn', {
  get() {
    original(this === required, log === replacement);
    return originalWarn;
  },
  configurable: true,
});
syncBuiltinESMExports();
original(info === undefined, 'info' in namespace, 'extra' in namespace, warn === originalWarn);
Object.defineProperty(required, 'warn', { value: originalWarn, writable: true, configurable: true });
required.info = originalInfo;
required.log = original;
syncBuiltinESMExports();
original(namespace.log === original, namespace.info === originalInfo);

required.log = replacement;
Object.defineProperty(required, 'info', {
  get() { throw 'info getter'; },
  configurable: true,
});
delete required.warn;
try {
  syncBuiltinESMExports();
} catch (error) {
  original(error, log === replacement, info === originalInfo, warn === originalWarn);
}
Object.defineProperty(required, 'info', { value: originalInfo, writable: true, configurable: true });
required.warn = originalWarn;
required.log = original;
syncBuiltinESMExports();
