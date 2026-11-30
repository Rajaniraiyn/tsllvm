import './side.mjs';
import initial, { value, bump, "a name" as renamed } from './values.mjs';
import current from './bridge.mjs';
import defaultFunction, * as funcs from './functions.mjs';
import * as ns from './bridge.mjs';
import { values } from './bridge.mjs';
import { same } from './diamond.mjs';

console.log(initial, value, current, renamed, same);
bump();
console.log(initial, value, current, ns.value, values["a name"]);
console.log(ns.default, ns.absent, defaultFunction(), funcs.named());
