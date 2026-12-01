const shorthand = 'x';
const key = 'computed';
const object = {
  shorthand,
  [key]: 1,
  method(a) { return this.computed + a; },
  get value() { return this.computed; },
  set value(v) { this.computed = v; },
};
console.log(object.shorthand, object[key], object.method(2), object.value);
object.value = 4.5;
console.log(object.value, object.computed++, ++object.computed);
object.computed = 'widened';
console.log(object.computed, 'value' in object, 'missing' in object);
object.other ||= 8;
console.log(delete object.computed, delete object.missing, object.computed, object.other);

function read(o, k) { return o[k]; }
const a = {x: 1, y: 2};
const b = {x: 3, y: 4};
console.log(read(a, 'x'), read(b, 'y'), read(a, 'x'));
a.x = -0;
b.x = a;
console.log(read(a, 'x'), read(b, 'x') === a);
delete a.x;
a.x = 'again';
console.log(a);

const prototype = {inherited: 12, y: 9};
const derived = {__proto__: prototype, y: 3, 10: 'ten', 2: 'two'};
console.log(derived.inherited, 'inherited' in derived, delete derived.inherited);
for (const k in derived) console.log(k, derived[k]);
console.log(derived, {__proto__: null, x: 2}, {['__proto__']: 5});
const shadow = Object.create({ inherited: 1 });
Object.defineProperty(shadow, 'inherited', { value: 2, configurable: true });
for (const k in shadow) console.log('unexpected key', k);
console.log('hidden shadow', 'inherited' in shadow, delete shadow.inherited);
for (const k in shadow) console.log('unshadowed', k);

const dictionary = {
  a: 1, b: 2, c: 3, d: 4, e: 5, f: 6, g: 7, h: 8, i: 9,
  j: 10, k: 11, l: 12, m: 13, n: 14, o: 15, p: 16, q: 17,
};
delete dictionary.a;
dictionary.a = 18;
let keys = '';
for (const k in dictionary) keys += k;
console.log(keys, dictionary.q, dictionary.a);

const coercing = { toString() { console.log('key conversion'); return 'x'; } };
a[coercing] = (console.log('rhs'), 2);
a[coercing] += (console.log('compound rhs'), 3);
console.log(a[coercing]);

const left = { valueOf() { console.log('left'); return 7; } };
const right = { valueOf() { console.log('right'); return 2; } };
console.log(left - right, left > right, left == 7, +right);
try {
  +{__proto__: null};
} catch (e) {
  console.log(e.name, e.message);
}

const inherited = { hiddenLater: 1, stable: 2 };
const mutating = { __proto__: inherited, first: 1, later: 2 };
let capturedFirst;
let capturedStable;
for (const k in mutating) {
  if (k === 'first') {
    capturedFirst = () => k;
    inherited.addedLater = 3;
    delete inherited.hiddenLater;
    delete mutating.later;
  } else {
    capturedStable = () => k;
  }
  console.log(k);
}
console.log(capturedFirst(), capturedStable());
try {
  for (let name in name) {}
} catch (e) {
  console.log(e.name, e.message);
}

const scalar = ({
  a: (console.log('first initializer'), 1),
  b: (console.log('second initializer'), 2),
  a: 3,
}).a;
console.log(scalar);

for (let n = 0; n < 50; ++n) dictionary['number' + n] = n;
delete dictionary.number31;
console.log(dictionary.number0, dictionary.number49, dictionary.number31, dictionary.b);
