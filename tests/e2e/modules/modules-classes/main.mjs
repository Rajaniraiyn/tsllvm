import Named, { Base } from './base.mjs';
import Anonymous from './anonymous.mjs';
import Legacy from './legacy.cjs';

class Local extends Named {
  value = 7;
}
const item = new Local();
const legacy = new Legacy(11);
const read = legacy.readLater;

console.log(item, item.read(), item instanceof Base, Named.preservesName() === Named);
console.log(Anonymous.name, Anonymous.inferred, legacy.entry === Legacy, read());
