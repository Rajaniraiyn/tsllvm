// Registry dispatch, real descriptors, and stable identity.
console.log(Object.prototype.toString.call(JSON), JSON[Symbol.toStringTag]);
console.log(Object.keys(JSON).length, JSON.parse.name, JSON.parse.length, JSON.stringify.length);
console.log(JSON === globalThis.JSON, JSON.parse === globalThis.JSON.parse);
const parse = JSON.parse;
const stringify = JSON.stringify;
const tag = Object.getOwnPropertyDescriptor(JSON, Symbol.toStringTag);
console.log(tag.value, tag.writable, tag.enumerable, tag.configurable);

const text = ' {"9":9,"2":2,"dup":1,"__proto__":{"fromJSON":true},"dup":2, "s":"\\ud800", "p":"\\ud834\\udd1e"} ';
const value = parse(text);
console.log(stringify(value), Object.getPrototypeOf(value) === Object.prototype);
console.log(Object.hasOwn(value, "__proto__"), value.__proto__.fromJSON, value.fromJSON);
console.log(Object.is(parse("-0"), -0), stringify(parse("-0")));
console.log(stringify(parse("[1e400,-1e400,5e-324,9007199254740993,1.25e-7,1e21]")));
console.log(stringify(["a\u0000\t\n\r\b\f", "\u2028\u2029", "\udfff", "\ud800a"]));
console.log(parse({toString() { return "true"; }}));

for (const invalid of ["", "01", "[1,]", "+1", "1.", "1e+", "-",
  '{"x" 1}', '{"x":1,}', '{"a":1}x', '"\\q"', '"\\u00xx"', '"a\nb"',
  "\ufeff{}", "[\r\n1 2]", "undefined", "012345678901234567890", "abcdefghijklmnopqrstu",
  '["a", "b",, null, -5, {}, [], 0]']) {
  try {
    parse(invalid);
  } catch (e) {
    console.log(e.name, e.message);
  }
}

const raw = JSON.rawJSON("900719925474099312345");
console.log(JSON.isRawJSON(raw), JSON.isRawJSON({rawJSON: raw.rawJSON}));
console.log(Object.getPrototypeOf(raw), Object.isFrozen(raw), stringify({raw}));
for (const invalid of ["", " 1", "1 ", "1x", "[]", "{}"]) {
  try { JSON.rawJSON(invalid); }
  catch (e) { console.log(e.name, e.message); }
}

JSON.parse = function (input) { return this === JSON ? input : "wrong receiver"; };
console.log(JSON.parse("replacement"), parse("12"));
JSON.parse = parse;
function changeParse() {
  JSON.parse = () => "new";
  return "7";
}
console.log(JSON.parse(changeParse()), JSON.parse("8"));
delete JSON.parse;
try { JSON.parse("0"); } catch (e) { console.log(e.name); }
globalThis.JSON = {parse(input) { return input + ":global"; }};
console.log(JSON.parse("replacement"), stringify({a: 1}));
