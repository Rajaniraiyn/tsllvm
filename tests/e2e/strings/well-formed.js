for (const value of ["", "é😀", "\ud800", "\udc00", "\udc00\ud800",
  "\ud800\ud800\udfff\udfff", "a\ud800b\udc00c", "\udbff\udfff"]) {
  console.log(JSON.stringify(value), value.isWellFormed(), JSON.stringify(value.toWellFormed()));
}

const receiver = {
  [Symbol.toPrimitive](hint) { console.log(hint); return "\ud800😀"; },
};
console.log(String.prototype.isWellFormed.call(receiver), String.prototype.toWellFormed.call(receiver));
for (const method of [String.prototype.isWellFormed, String.prototype.toWellFormed]) {
  console.log(method.name, method.length);
  for (const value of [null, Symbol()]) {
    try { method.call(value); } catch (error) { console.log(error.name, error.message); }
  }
}
