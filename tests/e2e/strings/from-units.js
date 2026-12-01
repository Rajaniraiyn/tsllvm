console.log(String.fromCharCode(65, -1, 0x10042, 67.9, NaN, Infinity).split("").map(c => c.charCodeAt(0)).join(","));
console.log(String.fromCodePoint(65, 0x1f600, 0x10ffff));
console.log(JSON.stringify(String.fromCodePoint.apply(null, [0xd800, 65, 0xdc00])));
console.log(String.fromCharCode().length, String.fromCodePoint().length);

for (const bad of [NaN, Infinity, -1, 0.5, 0x110000, 1n, Symbol()]) {
  try {
    String.fromCodePoint(
      { valueOf() { console.log("first"); return 65; } },
      bad,
      { valueOf() { console.log("late"); return 66; } },
    );
  } catch (error) {
    console.log(error.name, error.message, error instanceof RangeError, error instanceof TypeError);
  }
}

const saved = String.fromCharCode;
const descriptor = Object.getOwnPropertyDescriptor(String, "fromCharCode");
console.log(saved.name, saved.length, descriptor.writable, descriptor.enumerable, descriptor.configurable);
try {
  new saved(65);
} catch (error) {
  console.log(error.name);
}

function replace() {
  String.fromCharCode = (letter) => "wrapped " + saved(letter);
  return 67;
}
console.log(String.fromCharCode(replace(), 68));
console.log(String.fromCharCode(69), saved(70, 71));
const points = [];
for (let i = 0; i < 64; i++) points.push(0x1f600);
console.log(Reflect.apply(String.fromCodePoint, {}, points).length);
const mixed = saved(0xd800, 0, 0xd83d, 0xde00, 0xdc00);
console.log(JSON.stringify([mixed, mixed.toWellFormed(), Symbol(mixed).description]));
