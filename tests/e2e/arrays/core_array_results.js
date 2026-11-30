const saved = console.log;
const sym = Symbol("hidden from string enumeration");
const value = { b: 1, 7: "seven", 1: "one", get answer() { return 42; }, [sym]: 9 };
Object.defineProperty(value, "hidden", { value: 0, enumerable: false });
saved(Array.isArray(Object.keys(value)), Object.keys(value).join("|"));
saved(Object.values(value).join("|"));
const entries = Object.entries(value);
saved(Array.isArray(entries[0]), entries[0].join("|"), entries[3].join("|"));
saved(Object.keys([1, , 3]).join("|"), Object.values("ab").join("|"));
const changes = { get first() { delete this.second; return 1; }, second: 2 };
saved(Object.values(changes).join("|"));
saved("a::b::".split("::").join("|"), "a--b--c".split("--", 2).join("|"));
const units = "😀".split("");
saved(Array.isArray(units), units.length, units[0].charCodeAt(0), units[1].charCodeAt(0));
saved("".split("").length, "".split(",").length, "a".split(undefined)[0]);
saved("a,b".split(",", 0).length, "a,b,c".split(",", -1).length);
const separator = { [Symbol.split](text, limit) { return text + limit; } };
saved("xy".split(separator, 4));

const sealed = [1, , 3];
Object.seal(sealed);
sealed[0] = 4;
sealed[1] = 5;
saved(sealed.length, sealed[0], sealed[1], Object.isSealed(sealed), Object.isFrozen(sealed));
Object.freeze(sealed);
sealed[2] = 7;
saved(sealed[2], Object.isFrozen(sealed), Object.getOwnPropertyDescriptor(sealed, "length").writable);
const updates = [1, 2, 3];
Object.defineProperty(updates, "1", { configurable: false });
try { Object.defineProperty(updates, "length", { value: 0, writable: false }); }
catch (error) { saved(error.name, error.message, updates.length, updates[1], updates[2]); }
updates[2] = 8;
saved(updates[2], Object.getOwnPropertyDescriptor(updates, "length").writable);
Object.defineProperty(updates, "0", { get() { return 9; } });
saved(Object.keys(updates).join("|"), Object.values(updates).join("|"));

const canonicalArray = Array;
saved(globalThis.Array === canonicalArray);
globalThis.Array = (value) => "new " + value;
saved(Array(8), canonicalArray.isArray(Object.keys(value)));
globalThis.Array = canonicalArray;
