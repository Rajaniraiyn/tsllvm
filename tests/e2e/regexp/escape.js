const original = RegExp.escape;
const desc = Object.getOwnPropertyDescriptor(RegExp, "escape");
console.log(original.name, original.length, desc.writable, desc.enumerable, desc.configurable);
for (const input of ["", "first", "1st", "_prefix", "éa", "a-b^$\\.*+?()[]{}|/",
  ",=<>#&!%:;@~'`\"", " \f\n\r\t\v\u00a0\u2028\u2029\ufeff", "\u0000\ud800😀\udfff", "😀a"]) {
  console.log(JSON.stringify(RegExp.escape(input)));
}
try { RegExp.escape({ toString() { console.log("unexpected coercion"); return "x"; } }); }
catch (error) { console.log(error.name, error.message); }
RegExp.escape = input => "rewritten " + original(input);
console.log(RegExp.escape("a+b"), original("a+b"));
