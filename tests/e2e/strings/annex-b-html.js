const body = "<é>";
console.log(body.anchor('"&"'));
console.log(body.big(), body.blink(), body.bold(), body.fixed());
console.log(body.fontcolor('red"'), body.fontsize(3));
console.log(body.italics(), body.link("a?b&c"), body.small(), body.strike(), body.sub(), body.sup());

const receiver = { toString() { console.log("receiver"); return "text"; } };
const attribute = { toString() { console.log("attribute"); return '"' + "\ud800"; } };
console.log(JSON.stringify(String.prototype.link.call(receiver, attribute)));
console.log(String.prototype.bold.call(receiver, attribute));
console.log(body.fontcolor());

for (const getValue of [
  () => String.prototype.fontsize.call(null, attribute),
  () => body.anchor(Symbol()),
  () => new String.prototype.link(),
]) {
  try { getValue(); } catch (error) { console.log(error.name); }
}
const saved = String.prototype.bold;
const descriptor = Object.getOwnPropertyDescriptor(String.prototype, "bold");
console.log(saved.name, saved.length, descriptor.writable, descriptor.enumerable, descriptor.configurable);
String.prototype.bold = () => "wrapped";
console.log(body.bold(), saved.call(body));
