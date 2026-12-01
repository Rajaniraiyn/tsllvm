import consoleModule, { log } from 'node:console';
import { syncBuiltinESMExports } from 'node:module';
import { format } from 'node:util';

console.log('%O', { value: 1 });
log('%O', { value: 1 });

function print(pattern, value) {
  console.log(pattern, value);
}
const circular = { value: 2 };
circular.self = circular;
const custom = { toJSON(key) { return { key, value: 3 }; } };
print('%j', custom);
log('%j', circular);
console.log('%s / %s', format('%j', custom), format('%j', circular));

const numeric = {
  valueOf() { return 7; },
  toString() { return '12.5ms'; },
};
console.log('%d %i %f', numeric, numeric, numeric);
log('%d %i %f', numeric, numeric, numeric);

try {
  print('%j', { toJSON() { throw 'json throw'; } });
} catch (reason) {
  console.log(reason === 'json throw');
}

const original = log;
consoleModule.log = () => original('patched export');
syncBuiltinESMExports();
log('%j', custom);
consoleModule.log = original;
syncBuiltinESMExports();
log('%j', custom);
