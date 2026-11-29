import * as ns from './values.mjs';
import { expose } from './bridge.mjs';
import { bump } from './values.mjs';

const alias = ns;
console.log(alias === expose, alias['counter'], alias.__proto__, 'counter' in alias);
bump();
console.log(alias.counter, ns.counter, ns.receiver());
for (const key in alias) console.log(key);
try {
  alias.counter = 90;
} catch (e) {
  console.log(e.name);
}
console.log(alias.counter);
