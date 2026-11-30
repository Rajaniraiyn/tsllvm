const originalEscape = escape;
const originalUnescape = unescape;
console.log(escape("Az09_@*+-./ !%\u0000éĀ😀\ud800"));
console.log(JSON.stringify(unescape("%00%ff%u0100%ud83d%uDE00%uD800")));
console.log(unescape("%%41 %u12%41 %U0041 %u12g4 %g1 %9 %"));
console.log(unescape("%2520 %u0061b %uFFff+%C3%A9"));
console.log(escape(), unescape(), escape(12), unescape(true));

for (const fn of [originalEscape, originalUnescape]) {
  const desc = Object.getOwnPropertyDescriptor(globalThis, fn.name);
  console.log(fn.name, fn.length, desc.writable, desc.enumerable, desc.configurable);
  try { fn(Symbol()); } catch (error) { console.log(error.name); }
  try { new fn(); } catch (error) { console.log(error.name); }
}

const value = { toString() { console.log("coerce"); return "%41 "; } };
globalThis.escape = input => "wrapped " + originalEscape(input);
console.log(escape(value), originalUnescape(value));
