// difftest: compare-stderr
const original = console.log;
const warn = console.warn;
console.log = text => original("patched log", text);
console.group("title");
console.count("label");
console.groupEnd();
console.warn = (format, value) => original("patched warn", format, value);
console.assert(false, "message: %s", "argument");
console.warn = warn;
console.log = original;
console.count("label");
try { console.count(Symbol("label")); }
catch (error) { original(error.name, error.message); }
