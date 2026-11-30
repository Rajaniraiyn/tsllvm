const key = Symbol.for("native registry");
const iterator = Symbol.iterator;
const symbolFor = Symbol.for;
const original = globalThis.Symbol;
globalThis.Symbol = { replacement: true };
console.log(symbolFor("native registry") === key, iterator.description);
globalThis.Symbol = original;
console.log(Symbol.iterator === iterator, Symbol.keyFor(key));
