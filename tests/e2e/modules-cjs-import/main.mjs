import cjs, { "module.exports" as marker } from './value.cts';
import * as ns from './value.cts';
console.log(cjs, marker, ns.default);

import values, { bump, detach, read, same, value } from './values.cjs';
console.log(same, value, values.value, read());
bump();
console.log(value, values.value, read());
detach();
console.log(value, values.value, read());

import * as reexport from './reexport.cjs';
console.log(reexport.default === values, reexport.value, reexport.same);
