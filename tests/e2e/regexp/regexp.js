const token = /(?<word>[a-z]+?)(?<digits>\d+)?/dgi;
const input = "🎉A23 b!";
const first = token.exec(input);
console.log(first[0], first[1], first[2], first.index, first.input);
console.log(first.groups.word, first.groups.digits, first.indices[0], first.indices.groups.word);
console.log(token.lastIndex, token.source, token.flags, token.toString(), token);
const second = token.exec(input);
console.log(second[0], second[2], second.groups.digits, second.indices[2], token.lastIndex);
while (token.test(input)) {}
console.log(token.lastIndex);

console.log(/(z)((a+)?(b+)?(c))*/.exec("zaacbbbcac"));
console.log(/(a*)b\1+/.exec("baaaac"));
console.log(/(?<=([ab]+)([bc]+))$/.exec("abc"));
console.log(/(?=(a+))a*b\1/.exec("baabac"));
console.log(/(?!(a+))\1b/.exec("b"));
console.log(/(?<x>a)|(?<x>b)\k<x>/.exec("bb"));
console.log(/(a\1){2}/.exec("aa"));
console.log(/^second$/m.test("first\nsecond\nthird"), /end$/.test("end\n"));
console.log(/.(?s:.)/.test("a\n"), /\bK\b/iu.test("K"), /k/i.test("K"));
console.log(/ſ/iu.test("S"), /σ/iu.test("Σ"), /ß/i.test("SS"), /ẞ/iu.test("ß"));
console.log(/\p{sc=Grek}+/u.exec("¡Ωσ!")[0], /\p{L}/u.test("α"));
console.log(/[[a-z]--[aeiou]]+/v.exec("aeioust")[0], /[\p{L}&&\p{ASCII}]/v.test("α"));
console.log(/[\q{ab|a}]b/v.exec("ab")[0], /\p{RGI_Emoji_Flag_Sequence}/v.exec("🇮🇳")[0]);
console.log(/\P{Lowercase_Letter}/iu.test("a"), /\P{Lowercase_Letter}/iv.test("a"));
console.log(/./d.exec("😀").indices[0], /./du.exec("😀").indices[0]);
console.log(/\uD800/u.test("\uD800"), /\uDE00/u.test("😀"));

const sticky = /./uy;
sticky.lastIndex = 1;
console.log(sticky.exec("😀").index, sticky.lastIndex);
console.log(sticky.exec("😀"), sticky.lastIndex);
const empty = /(?:)/g;
console.log(empty.exec(""), empty.lastIndex, empty.exec("").index, empty.lastIndex);

const made = RegExp("[/]+", "sg");
const literal = /[/]+/gs;
console.log(made, literal, made !== literal, made.exec("//")[0]);
console.log(new RegExp("/\n"), new RegExp(), RegExp("\\d+", "g").exec("a12")[0]);
const mutable = /a/;
const original = mutable.exec;
mutable.exec = function (input) { return input === "a" ? null : []; };
console.log(mutable.test("a"), mutable.test("b"), original.call(mutable, "a")[0]);
mutable.detail = 3;
console.log(mutable);

// Prioritized walks over the regular subset retain leftmost/greedy semantics.
console.log(/a*a*bc/.exec("xxaaaabc")[0], /a*?a*a/.exec("aa")[0]);
console.log(/(?:ab|a)*b/.exec("aab")[0]);
console.log(/a*a*a*a*a*a*b/.test("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa!"));
console.log(/a+|bc/.exec("bcaaa")[0]);

const emoji = /\p{RGI_Emoji}/v;
console.log(emoji.exec("!👩‍💻👍🏿")[0], emoji.exec("😊")[0]);
console.log(/[\q{ab|abc|abcd}]cd/v.exec("abcd")[0]);
console.log(/(?<=[\q{ab|b}])c/v.exec("abc")[0]);

const source = "[a-z]";
const suffix = "+";
const constructorFlags = "i";
console.log(RegExp(source + suffix, constructorFlags).exec("123XY")[0]);
console.log(new RegExp(`^${source}${suffix}$`, "u").test("xy"));
console.log(RegExp(undefined, undefined).source, new RegExp("\uD800", "u").test("\uD800"));

try {
  new RegExp("x", "gg");
} catch (error) {
  console.log(error.name, error.message);
}
try {
  RegExp("(", "u");
} catch (error) {
  console.log(error.name, error.message);
}

const asObject = ({}).toString;
console.log(asObject.call(/x/));
try {
  (/x/).toString.call(3);
} catch (error) {
  console.log(error.message);
}

function selectPattern(which) {
  const selection = which ? "a+" : "b+";
  return new RegExp(selection, which ? "ig" : "y");
}
console.log(selectPattern(true).exec("xxAA")[0], selectPattern(false).exec("bb")[0]);

const rePrototype = RegExp.prototype;
console.log(rePrototype === (/x/).__proto__, rePrototype.source, rePrototype.global, rePrototype.toString());
const savedExec = rePrototype.exec;
rePrototype.exec = function (input) { return input === "prefix" ? [] : null; };
console.log(/x/.test("prefix"), /x/.test("x"), savedExec.call(/x/, "x")[0]);
rePrototype.exec = savedExec;
console.log(/x/.test("x"));

const nested = /x/g;
nested.detail = 4;
console.log({ a: { b: { c: nested } } });
nested.__proto__ = {};
console.log(nested);
nested.__proto__ = null;
console.log(nested);
