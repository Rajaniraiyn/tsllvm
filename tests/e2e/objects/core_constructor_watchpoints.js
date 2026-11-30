const fromNumber = Number;
const original = console.log;
function replace() {
  globalThis.Number = value => "replacement " + value;
  return "4";
}
original(Number(replace()));
original(Number("5"), fromNumber("6"));
delete globalThis.Number;
original(typeof Number);
try { Number(9); } catch (error) { original(error.name); }
globalThis.Number = fromNumber;
original(Number("7"));

function Replacement(value) { this.value = value; }
function replaceConstructor() {
  globalThis.Number = Replacement;
  return 8;
}
const boxed = new Number(replaceConstructor());
original(boxed.valueOf(), (new Number(9)).value);
