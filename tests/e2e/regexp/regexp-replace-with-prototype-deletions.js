delete String.prototype.charAt;
delete String.prototype.indexOf;
console.log(/a/[Symbol.replace]("a1a", "x"));
