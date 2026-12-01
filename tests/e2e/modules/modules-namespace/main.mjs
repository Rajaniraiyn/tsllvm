import * as ns from './values.mjs';
import { expose } from './bridge.mjs';
import { bump } from './values.mjs';

const alias = ns;
console.log(alias === expose, alias['counter'], alias.__proto__, 'counter' in alias);
bump();
console.log(alias.counter, ns['counter'], ns.receiver());
for (const key in alias) console.log(key);
try {
  alias.counter = 90;
} catch (e) {
  console.log(e.name);
}
console.log(alias.counter);

const descriptor = Object.getOwnPropertyDescriptor(ns, "counter");
console.log(descriptor.value, descriptor.writable, descriptor.enumerable, descriptor.configurable);
console.log(Object.isExtensible(ns), Object.isSealed(ns), Object.isFrozen(ns));
Object.defineProperty(ns, "counter", { value: ns.counter });
try { Object.freeze(ns); } catch (error) { console.log(error.name); }


// Defining a compatible live export leaves it linked to the original cell.
bump();
const updated = Object.getOwnPropertyDescriptor(alias, "counter");
console.log(descriptor.value, updated.value, alias.counter);
try { Object.defineProperty(alias, "counter", { value: descriptor.value }); }
catch (error) { console.log(error.name); }

const tag = Symbol.toStringTag;
const keys = Reflect.ownKeys(alias);
const symbols = Object.getOwnPropertySymbols(expose);
const tagDescriptor = Object.getOwnPropertyDescriptor(alias, tag);
console.log(keys.length, keys[0], keys[1], keys[2], keys[3] === tag);
console.log(symbols.length, symbols[0] === tag, ns[tag]);
console.log(tagDescriptor.value, tagDescriptor.writable, tagDescriptor.enumerable, tagDescriptor.configurable);
console.log(Reflect.defineProperty(ns, tag, { value: 'Module', writable: false }),
            Reflect.defineProperty(ns, tag, { writable: true }),
            Reflect.defineProperty(ns, tag, { value: 'Other' }),
            Reflect.deleteProperty(ns, tag));
console.log((await import('./values.mjs')) === ns);
